#ifndef XT60_USB_HOST_H
#define XT60_USB_HOST_H

#include "ch32v20x.h"
#include "ch32v20x_usb.h"

#define XT60_USB_HOST_PACKET_SIZE            64U

#define XT60_USB_ROOT_DEV_DISCONNECT         0U
#define XT60_USB_ROOT_DEV_CONNECTED          1U
#define XT60_USB_ROOT_DEV_FAILED             2U
#define XT60_USB_ROOT_DEV_SUCCESS            3U

#define XT60_USB_ERR_SUCCESS                 0x00U
#define XT60_USB_ERR_DISCONNECT              0x16U
#define XT60_USB_ERR_TRANSFER                0x20U
#define XT60_USB_ERR_BUFFER_OVER             0x17U
#define XT60_USB_ERR_UNKNOWN                 0xFEU

#define XT60_USB_SPEED_LOW                   0x00U
#define XT60_USB_SPEED_FULL                  0x01U

void xt60_usb_host_init(void);
uint8_t xt60_usb_host_check_root_port_status(uint8_t device_status);
uint8_t xt60_usb_host_check_root_port_enable(void);
uint8_t xt60_usb_host_is_root_port_attached(void);
uint8_t xt60_usb_host_check_root_port_speed(void);
void xt60_usb_host_set_self_addr(uint8_t addr);
void xt60_usb_host_set_self_speed(uint8_t speed);
void xt60_usb_host_reset_root_port(uint8_t mode);
uint8_t xt60_usb_host_enable_root_port(uint8_t *speed);
uint8_t xt60_usb_host_get_device_descriptor(uint8_t *ep0_size, uint8_t *buf);
uint8_t xt60_usb_host_get_config_descriptor(uint8_t ep0_size, uint8_t *buf, uint16_t buf_len, uint16_t *cfg_len);
uint8_t xt60_usb_host_get_string_descriptor(uint8_t ep0_size, uint8_t str_num, uint8_t *buf);
uint8_t xt60_usb_host_set_usb_address(uint8_t ep0_size, uint8_t addr);
uint8_t xt60_usb_host_set_usb_config(uint8_t ep0_size, uint8_t cfg_value);
uint8_t xt60_usb_host_clear_endp_stall(uint8_t ep0_size, uint8_t endp_num);
uint8_t xt60_usb_host_get_endp_data(uint8_t endp_num, uint8_t *endp_tog, uint8_t *buf, uint16_t *len);
uint8_t xt60_usb_host_hid_set_idle(uint8_t ep0_size, uint8_t intf_num, uint8_t duration, uint8_t report_id);
uint8_t xt60_usb_host_hid_set_protocol(uint8_t ep0_size, uint8_t intf_num, uint8_t protocol);

#endif
