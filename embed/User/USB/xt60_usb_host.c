#include "USB/xt60_usb_host.h"

#include "rtthread.h"

#include <string.h>

#define XT60_USB_WAIT_TRANSFER_CNT           1000U
#define XT60_USB_CTRL_TIMEOUT_CNT            (200000U / 20U)
#define XT60_USB_BUS_RESET_TIME_MS           11U
#define XT60_USB_SETUP_REQUEST               ((PUSB_SETUP_REQ)g_usbfs_tx_buf)

__attribute__((aligned(4))) static uint8_t g_usbfs_rx_buf[XT60_USB_HOST_PACKET_SIZE];
__attribute__((aligned(4))) static uint8_t g_usbfs_tx_buf[XT60_USB_HOST_PACKET_SIZE];

static const uint8_t g_setup_get_dev_desc[] =
{
    USB_REQ_TYP_IN, USB_GET_DESCRIPTOR, 0x00, USB_DESCR_TYP_DEVICE, 0x00, 0x00, sizeof(USB_DEV_DESCR), 0x00
};

static const uint8_t g_setup_get_cfg_desc[] =
{
    USB_REQ_TYP_IN, USB_GET_DESCRIPTOR, 0x00, USB_DESCR_TYP_CONFIG, 0x00, 0x00, 0x04, 0x00
};

static const uint8_t g_setup_get_str_desc[] =
{
    USB_REQ_TYP_IN, USB_GET_DESCRIPTOR, 0x00, USB_DESCR_TYP_STRING, 0x09, 0x04, 0x04, 0x00
};

static const uint8_t g_setup_set_addr[] =
{
    USB_REQ_TYP_OUT, USB_SET_ADDRESS, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const uint8_t g_setup_set_config[] =
{
    USB_REQ_TYP_OUT, USB_SET_CONFIGURATION, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const uint8_t g_setup_clear_endp_stall[] =
{
    USB_REQ_TYP_OUT | USB_REQ_RECIP_ENDP, USB_CLEAR_FEATURE, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const uint8_t g_setup_hid_set_idle[] =
{
    0x21, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static const uint8_t g_setup_hid_set_protocol[] =
{
    0x21, 0x0B, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static void xt60_usb_host_delay_us(uint32_t us)
{
    volatile uint32_t count;

    count = (SystemCoreClock / 4000000U) * us;
    while (count--)
    {
        __NOP();
    }
}

static void xt60_usb_host_clock_init(void)
{
    RCC_ClocksTypeDef clocks = {0};

    RCC_GetClocksFreq(&clocks);

    if (clocks.SYSCLK_Frequency == 144000000U)
    {
        RCC_USBCLKConfig(RCC_USBCLKSource_PLLCLK_Div3);
    }
    else if (clocks.SYSCLK_Frequency == 96000000U)
    {
        RCC_USBCLKConfig(RCC_USBCLKSource_PLLCLK_Div2);
    }
    else if (clocks.SYSCLK_Frequency == 48000000U)
    {
        RCC_USBCLKConfig(RCC_USBCLKSource_PLLCLK_Div1);
    }
#if defined(CH32V20x_D8W) || defined(CH32V20x_D8)
    else if ((clocks.SYSCLK_Frequency == 240000000U) && (RCC_USB5PRE_JUDGE() == SET))
    {
        RCC_USBCLKConfig(RCC_USBCLKSource_PLLCLK_Div5);
    }
#endif

    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_USBFS, ENABLE);
}

static uint8_t xt60_usb_host_transact(uint8_t endp_pid, uint8_t endp_tog, uint16_t timeout)
{
    uint8_t result;
    uint8_t retry;
    uint16_t i;

    USBFSH->HOST_TX_CTRL = endp_tog;
    USBFSH->HOST_RX_CTRL = endp_tog;

    retry = 0;
    do
    {
        USBFSH->HOST_EP_PID = endp_pid;
        USBFSH->INT_FG = USBFS_UIF_TRANSFER;

        for (i = XT60_USB_WAIT_TRANSFER_CNT; (i != 0U) && ((USBFSH->INT_FG & USBFS_UIF_TRANSFER) == 0U); i--)
        {
            xt60_usb_host_delay_us(1U);
        }

        USBFSH->HOST_EP_PID = 0x00U;
        if ((USBFSH->INT_FG & USBFS_UIF_TRANSFER) == 0U)
        {
            return XT60_USB_ERR_UNKNOWN;
        }

        if ((USBFSH->INT_ST & USBFS_UIS_TOG_OK) != 0U)
        {
            return XT60_USB_ERR_SUCCESS;
        }

        result = USBFSH->INT_ST & USBFS_UIS_H_RES_MASK;
        if (result == USB_PID_STALL)
        {
            return (uint8_t)(result | XT60_USB_ERR_TRANSFER);
        }

        if (result == USB_PID_NAK)
        {
            if (timeout == 0U)
            {
                return (uint8_t)(result | XT60_USB_ERR_TRANSFER);
            }
            if (timeout < 0xFFFFU)
            {
                timeout--;
            }
            retry--;
        }
        else
        {
            switch (endp_pid >> 4)
            {
            case USB_PID_SETUP:
            case USB_PID_OUT:
                if (result != 0U)
                {
                    return (uint8_t)(result | XT60_USB_ERR_TRANSFER);
                }
                break;

            case USB_PID_IN:
                if ((result != USB_PID_DATA0) && (result != USB_PID_DATA1) && (result != 0U))
                {
                    return (uint8_t)(result | XT60_USB_ERR_TRANSFER);
                }
                break;

            default:
                return XT60_USB_ERR_UNKNOWN;
            }
        }

        xt60_usb_host_delay_us(20U);

        if ((USBFSH->INT_FG & USBFS_UIF_DETECT) != 0U)
        {
            xt60_usb_host_delay_us(200U);
            if (xt60_usb_host_check_root_port_enable() == 0U)
            {
                return XT60_USB_ERR_DISCONNECT;
            }
            USBFSH->INT_FG = USBFS_UIF_DETECT;
        }
    } while (++retry < 10U);

    return XT60_USB_ERR_TRANSFER;
}

static uint8_t xt60_usb_host_ctrl_transfer(uint8_t ep0_size, uint8_t *buf, uint16_t *len)
{
    uint8_t status;
    uint16_t remain_len;
    uint16_t rx_len;
    uint16_t i;

    xt60_usb_host_delay_us(100U);

    if (len != RT_NULL)
    {
        *len = 0U;
    }

    USBFSH->HOST_TX_LEN = sizeof(USB_SETUP_REQ);
    status = xt60_usb_host_transact((USB_PID_SETUP << 4) | 0x00U, 0x00U, XT60_USB_CTRL_TIMEOUT_CNT);
    if (status != XT60_USB_ERR_SUCCESS)
    {
        return status;
    }

    USBFSH->HOST_TX_CTRL = USBFS_UH_T_TOG | USBFS_UH_R_TOG;
    USBFSH->HOST_RX_CTRL = USBFS_UH_T_TOG | USBFS_UH_R_TOG;

    remain_len = XT60_USB_SETUP_REQUEST->wLength;
    if ((remain_len != 0U) && (buf != RT_NULL))
    {
        if ((XT60_USB_SETUP_REQUEST->bRequestType & USB_REQ_TYP_IN) != 0U)
        {
            while (remain_len != 0U)
            {
                xt60_usb_host_delay_us(100U);
                status = xt60_usb_host_transact((USB_PID_IN << 4) | 0x00U, USBFSH->HOST_RX_CTRL, XT60_USB_CTRL_TIMEOUT_CNT);
                if (status != XT60_USB_ERR_SUCCESS)
                {
                    return status;
                }

                USBFSH->HOST_RX_CTRL ^= USBFS_UH_R_TOG;
                rx_len = (USBFSH->RX_LEN < remain_len) ? USBFSH->RX_LEN : remain_len;
                remain_len -= rx_len;

                if (len != RT_NULL)
                {
                    *len += rx_len;
                }

                for (i = 0; i < rx_len; i++)
                {
                    buf[i] = g_usbfs_rx_buf[i];
                }
                buf += rx_len;

                if ((USBFSH->RX_LEN == 0U) || ((USBFSH->RX_LEN & (ep0_size - 1U)) != 0U))
                {
                    break;
                }
            }

            USBFSH->HOST_TX_LEN = 0U;
        }
        else
        {
            while (remain_len != 0U)
            {
                USBFSH->HOST_TX_LEN = (remain_len >= ep0_size) ? ep0_size : remain_len;

                for (i = 0; i < USBFSH->HOST_TX_LEN; i++)
                {
                    g_usbfs_tx_buf[i] = buf[i];
                }

                xt60_usb_host_delay_us(100U);
                status = xt60_usb_host_transact((USB_PID_OUT << 4) | 0x00U, USBFSH->HOST_TX_CTRL, XT60_USB_CTRL_TIMEOUT_CNT);
                if (status != XT60_USB_ERR_SUCCESS)
                {
                    return status;
                }

                USBFSH->HOST_TX_CTRL ^= USBFS_UH_T_TOG;
                remain_len -= USBFSH->HOST_TX_LEN;
                if (len != RT_NULL)
                {
                    *len += USBFSH->HOST_TX_LEN;
                }
                buf += USBFSH->HOST_TX_LEN;
            }
        }
    }

    xt60_usb_host_delay_us(100U);
    status = xt60_usb_host_transact((USBFSH->HOST_TX_LEN != 0U) ? ((USB_PID_IN << 4) | 0x00U) : ((USB_PID_OUT << 4) | 0x00U),
                                    USBFS_UH_R_TOG | USBFS_UH_T_TOG,
                                    XT60_USB_CTRL_TIMEOUT_CNT);
    if (status != XT60_USB_ERR_SUCCESS)
    {
        return status;
    }

    if ((USBFSH->HOST_TX_LEN == 0U) || (USBFSH->RX_LEN == 0U))
    {
        return XT60_USB_ERR_SUCCESS;
    }

    return XT60_USB_ERR_BUFFER_OVER;
}

void xt60_usb_host_init(void)
{
    xt60_usb_host_clock_init();

    USBFSH->BASE_CTRL = USBFS_UC_HOST_MODE;
    while ((USBFSH->BASE_CTRL & USBFS_UC_HOST_MODE) == 0U)
    {
    }

    USBFSH->HOST_CTRL = 0x00U;
    USBFSH->DEV_ADDR = 0x00U;
    USBFSH->HOST_EP_MOD = USBFS_UH_EP_TX_EN | USBFS_UH_EP_RX_EN;
    USBFSH->HOST_RX_DMA = (uint32_t)g_usbfs_rx_buf;
    USBFSH->HOST_TX_DMA = (uint32_t)g_usbfs_tx_buf;
    USBFSH->HOST_RX_CTRL = 0x00U;
    USBFSH->HOST_TX_CTRL = 0x00U;
    USBFSH->BASE_CTRL = USBFS_UC_HOST_MODE | USBFS_UC_INT_BUSY | USBFS_UC_DMA_EN;
    USBFSH->INT_FG = 0xFFU;
    USBFSH->INT_EN = USBFS_UIE_TRANSFER | USBFS_UIE_DETECT;
}

uint8_t xt60_usb_host_check_root_port_status(uint8_t device_status)
{
    if ((USBFSH->INT_FG & USBFS_UIF_DETECT) == 0U)
    {
        return XT60_USB_ROOT_DEV_FAILED;
    }

    USBFSH->INT_FG = USBFS_UIF_DETECT;
    if ((USBFSH->MIS_ST & USBFS_UMS_DEV_ATTACH) != 0U)
    {
        if ((device_status == XT60_USB_ROOT_DEV_DISCONNECT) ||
            ((device_status != XT60_USB_ROOT_DEV_FAILED) && (xt60_usb_host_check_root_port_enable() == 0U)))
        {
            return XT60_USB_ROOT_DEV_CONNECTED;
        }

        return XT60_USB_ROOT_DEV_FAILED;
    }

    return XT60_USB_ROOT_DEV_DISCONNECT;
}

uint8_t xt60_usb_host_check_root_port_enable(void)
{
    return (uint8_t)(USBFSH->HOST_CTRL & USBFS_UH_PORT_EN);
}

uint8_t xt60_usb_host_is_root_port_attached(void)
{
    return (uint8_t)(USBFSH->MIS_ST & USBFS_UMS_DEV_ATTACH);
}

uint8_t xt60_usb_host_check_root_port_speed(void)
{
    return ((USBFSH->MIS_ST & USBFS_UMS_DM_LEVEL) != 0U) ? XT60_USB_SPEED_LOW : XT60_USB_SPEED_FULL;
}

void xt60_usb_host_set_self_addr(uint8_t addr)
{
    USBFSH->DEV_ADDR = (USBFSH->DEV_ADDR & USBFS_UDA_GP_BIT) | (addr & USBFS_USB_ADDR_MASK);
}

void xt60_usb_host_set_self_speed(uint8_t speed)
{
    if (speed == XT60_USB_SPEED_FULL)
    {
        USBFSH->BASE_CTRL &= (uint8_t)~USBFS_UC_LOW_SPEED;
        USBFSH->HOST_CTRL &= (uint8_t)~USBFS_UH_LOW_SPEED;
        USBFSH->HOST_SETUP &= (uint8_t)~USBFS_UH_PRE_PID_EN;
    }
    else
    {
        USBFSH->BASE_CTRL |= USBFS_UC_LOW_SPEED;
        USBFSH->HOST_CTRL |= USBFS_UH_LOW_SPEED;
        USBFSH->HOST_SETUP |= USBFS_UH_PRE_PID_EN;
    }
}

void xt60_usb_host_reset_root_port(uint8_t mode)
{
    xt60_usb_host_set_self_addr(0x00U);
    xt60_usb_host_set_self_speed(XT60_USB_SPEED_FULL);

    if (mode <= 1U)
    {
        USBFSH->HOST_CTRL |= USBFS_UH_BUS_RESET;
    }
    if (mode == 0U)
    {
        rt_thread_mdelay(XT60_USB_BUS_RESET_TIME_MS);
    }
    if (mode != 1U)
    {
        USBFSH->HOST_CTRL &= (uint8_t)~USBFS_UH_BUS_RESET;
    }

    rt_thread_mdelay(2);

    if (((USBFSH->INT_FG & USBFS_UIF_DETECT) != 0U) && ((USBFSH->MIS_ST & USBFS_UMS_DEV_ATTACH) != 0U))
    {
        USBFSH->INT_FG = USBFS_UIF_DETECT;
    }
}

uint8_t xt60_usb_host_enable_root_port(uint8_t *speed)
{
    if ((USBFSH->MIS_ST & USBFS_UMS_DEV_ATTACH) == 0U)
    {
        return XT60_USB_ERR_DISCONNECT;
    }

    if (xt60_usb_host_check_root_port_enable() == 0U)
    {
        *speed = xt60_usb_host_check_root_port_speed();
        if (*speed == XT60_USB_SPEED_LOW)
        {
            xt60_usb_host_set_self_speed(XT60_USB_SPEED_LOW);
        }
    }

    USBFSH->HOST_CTRL |= USBFS_UH_PORT_EN;
    USBFSH->HOST_SETUP |= USBFS_UH_SOF_EN;
    return XT60_USB_ERR_SUCCESS;
}

uint8_t xt60_usb_host_get_device_descriptor(uint8_t *ep0_size, uint8_t *buf)
{
    uint16_t len = 0;
    uint8_t status;

    *ep0_size = DEFAULT_ENDP0_SIZE;
    memcpy(XT60_USB_SETUP_REQUEST, g_setup_get_dev_desc, sizeof(USB_SETUP_REQ));
    status = xt60_usb_host_ctrl_transfer(*ep0_size, buf, &len);
    if (status != XT60_USB_ERR_SUCCESS)
    {
        return status;
    }

    *ep0_size = ((PUSB_DEV_DESCR)buf)->bMaxPacketSize0;
    if (len < XT60_USB_SETUP_REQUEST->wLength)
    {
        return XT60_USB_ERR_BUFFER_OVER;
    }

    return XT60_USB_ERR_SUCCESS;
}

uint8_t xt60_usb_host_get_config_descriptor(uint8_t ep0_size, uint8_t *buf, uint16_t buf_len, uint16_t *cfg_len)
{
    uint8_t status;

    memcpy(XT60_USB_SETUP_REQUEST, g_setup_get_cfg_desc, sizeof(USB_SETUP_REQ));
    status = xt60_usb_host_ctrl_transfer(ep0_size, buf, cfg_len);
    if (status != XT60_USB_ERR_SUCCESS)
    {
        return status;
    }

    if (*cfg_len < XT60_USB_SETUP_REQUEST->wLength)
    {
        return XT60_USB_ERR_BUFFER_OVER;
    }

    XT60_USB_SETUP_REQUEST->wLength = (uint16_t)buf[2] | ((uint16_t)buf[3] << 8);
    if (XT60_USB_SETUP_REQUEST->wLength > buf_len)
    {
        XT60_USB_SETUP_REQUEST->wLength = buf_len;
    }

    status = xt60_usb_host_ctrl_transfer(ep0_size, buf, cfg_len);
    if (status != XT60_USB_ERR_SUCCESS)
    {
        return status;
    }
    if (*cfg_len < XT60_USB_SETUP_REQUEST->wLength)
    {
        return XT60_USB_ERR_BUFFER_OVER;
    }

    return XT60_USB_ERR_SUCCESS;
}

uint8_t xt60_usb_host_get_string_descriptor(uint8_t ep0_size, uint8_t str_num, uint8_t *buf)
{
    uint16_t len = 0;
    uint8_t status;

    memcpy(XT60_USB_SETUP_REQUEST, g_setup_get_str_desc, sizeof(USB_SETUP_REQ));
    XT60_USB_SETUP_REQUEST->wValue = ((uint16_t)USB_DESCR_TYP_STRING << 8) | str_num;
    status = xt60_usb_host_ctrl_transfer(ep0_size, buf, &len);
    if (status != XT60_USB_ERR_SUCCESS)
    {
        return status;
    }
    if (len < XT60_USB_SETUP_REQUEST->wLength)
    {
        return XT60_USB_ERR_BUFFER_OVER;
    }

    XT60_USB_SETUP_REQUEST->wLength = buf[0];
    status = xt60_usb_host_ctrl_transfer(ep0_size, buf, &len);
    if (status != XT60_USB_ERR_SUCCESS)
    {
        return status;
    }
    if (len < XT60_USB_SETUP_REQUEST->wLength)
    {
        return XT60_USB_ERR_BUFFER_OVER;
    }

    return XT60_USB_ERR_SUCCESS;
}

uint8_t xt60_usb_host_set_usb_address(uint8_t ep0_size, uint8_t addr)
{
    uint8_t status;

    memcpy(XT60_USB_SETUP_REQUEST, g_setup_set_addr, sizeof(USB_SETUP_REQ));
    XT60_USB_SETUP_REQUEST->wValue = addr;
    status = xt60_usb_host_ctrl_transfer(ep0_size, RT_NULL, RT_NULL);
    if (status != XT60_USB_ERR_SUCCESS)
    {
        return status;
    }

    xt60_usb_host_set_self_addr(addr);
    return XT60_USB_ERR_SUCCESS;
}

uint8_t xt60_usb_host_set_usb_config(uint8_t ep0_size, uint8_t cfg_value)
{
    memcpy(XT60_USB_SETUP_REQUEST, g_setup_set_config, sizeof(USB_SETUP_REQ));
    XT60_USB_SETUP_REQUEST->wValue = cfg_value;
    return xt60_usb_host_ctrl_transfer(ep0_size, RT_NULL, RT_NULL);
}

uint8_t xt60_usb_host_clear_endp_stall(uint8_t ep0_size, uint8_t endp_num)
{
    memcpy(XT60_USB_SETUP_REQUEST, g_setup_clear_endp_stall, sizeof(USB_SETUP_REQ));
    XT60_USB_SETUP_REQUEST->wIndex = endp_num;
    return xt60_usb_host_ctrl_transfer(ep0_size, RT_NULL, RT_NULL);
}

uint8_t xt60_usb_host_get_endp_data(uint8_t endp_num, uint8_t *endp_tog, uint8_t *buf, uint16_t *len)
{
    uint8_t status;
    uint16_t i;

    status = xt60_usb_host_transact((USB_PID_IN << 4) | endp_num, *endp_tog, 0U);
    if (status != XT60_USB_ERR_SUCCESS)
    {
        return status;
    }

    *len = USBFSH->RX_LEN;
    *endp_tog ^= USBFS_UH_R_TOG;
    for (i = 0; i < *len; i++)
    {
        buf[i] = g_usbfs_rx_buf[i];
    }

    return XT60_USB_ERR_SUCCESS;
}

uint8_t xt60_usb_host_hid_set_idle(uint8_t ep0_size, uint8_t intf_num, uint8_t duration, uint8_t report_id)
{
    memcpy(XT60_USB_SETUP_REQUEST, g_setup_hid_set_idle, sizeof(USB_SETUP_REQ));
    XT60_USB_SETUP_REQUEST->wValue = ((uint16_t)duration << 8) | report_id;
    XT60_USB_SETUP_REQUEST->wIndex = intf_num;
    return xt60_usb_host_ctrl_transfer(ep0_size, RT_NULL, RT_NULL);
}

uint8_t xt60_usb_host_hid_set_protocol(uint8_t ep0_size, uint8_t intf_num, uint8_t protocol)
{
    memcpy(XT60_USB_SETUP_REQUEST, g_setup_hid_set_protocol, sizeof(USB_SETUP_REQ));
    XT60_USB_SETUP_REQUEST->wValue = protocol;
    XT60_USB_SETUP_REQUEST->wIndex = intf_num;
    return xt60_usb_host_ctrl_transfer(ep0_size, RT_NULL, RT_NULL);
}
