#include "shell/xt60_shell.h"

#include "app/xt60_app.h"
#include "protocol/xt60_protocol.h"

#include <string.h>

typedef int (*xt60_cmd_handler_t)(int argc, char **argv);

typedef struct
{
    const char *name;
    xt60_cmd_handler_t handler;
} xt60_cmd_entry_t;

static unsigned char ascii_tolower(unsigned char c)
{
    if ((c >= 'A') && (c <= 'Z'))
    {
        return (unsigned char)(c - 'A' + 'a');
    }

    return c;
}

static int str_ieq(const char *a, const char *b)
{
    unsigned char ca;
    unsigned char cb;

    if ((a == RT_NULL) || (b == RT_NULL))
    {
        return 0;
    }

    while (*a && *b)
    {
        ca = ascii_tolower((unsigned char)*a);
        cb = ascii_tolower((unsigned char)*b);
        if (ca != cb)
        {
            return 0;
        }
        a++;
        b++;
    }

    return (*a == '\0') && (*b == '\0');
}

static xt60_switch_t parse_switch(const char *s)
{
    if (s == RT_NULL)
    {
        return XT60_SWITCH_INVALID;
    }

    if (str_ieq(s, "on"))
    {
        return XT60_SWITCH_ON;
    }

    if (str_ieq(s, "off"))
    {
        return XT60_SWITCH_OFF;
    }

    if (str_ieq(s, "tog"))
    {
        return XT60_SWITCH_TOG;
    }

    return XT60_SWITCH_INVALID;
}

static int parse_float(const char *s, float *out)
{
    rt_uint32_t integer = 0U;
    rt_uint32_t fraction = 0U;
    rt_uint32_t scale = 1U;
    rt_bool_t seen_dot = RT_FALSE;
    rt_bool_t seen_digit = RT_FALSE;
    rt_bool_t negative = RT_FALSE;
    char c;

    if ((s == RT_NULL) || (out == RT_NULL))
    {
        return 0;
    }

    if (*s == '-')
    {
        negative = RT_TRUE;
        s++;
    }
    else if (*s == '+')
    {
        s++;
    }

    if (*s == '\0')
    {
        return 0;
    }

    while ((c = *s++) != '\0')
    {
        if ((c >= '0') && (c <= '9'))
        {
            seen_digit = RT_TRUE;
            if (seen_dot)
            {
                fraction = fraction * 10U + (rt_uint32_t)(c - '0');
                scale *= 10U;
            }
            else
            {
                integer = integer * 10U + (rt_uint32_t)(c - '0');
            }
            continue;
        }

        if ((c == '.') && (seen_dot == RT_FALSE))
        {
            seen_dot = RT_TRUE;
            continue;
        }

        return 0;
    }

    if (seen_digit == RT_FALSE)
    {
        return 0;
    }

    *out = (float)integer;
    if (scale > 1U)
    {
        *out += (float)fraction / (float)scale;
    }
    if (negative)
    {
        *out = -*out;
    }

    return 1;
}

static int power_cmd(int argc, char **argv)
{
    xt60_switch_t sw;

    if (argc != 2)
    {
        rt_kprintf("usage: power on|off|tog\r\n");
        return -1;
    }

    sw = parse_switch(argv[1]);
    if (xt60_app_power_command(sw) != 0)
    {
        rt_kprintf("usage: power on|off|tog\r\n");
        return -1;
    }

    return 0;
}

static int set_uv_cmd(int argc, char **argv)
{
    xt60_switch_t sw;
    float v;

    if (argc != 2)
    {
        rt_kprintf("usage: set-uv <voltage>|on|off|tog\r\n");
        return -1;
    }

    sw = parse_switch(argv[1]);
    if (xt60_app_set_uv_command(sw, 0.0f, RT_FALSE) == 0)
    {
        return 0;
    }
    if (parse_float(argv[1], &v) && (v > 0.0f) &&
        (xt60_app_set_uv_command(XT60_SWITCH_INVALID, v, RT_TRUE) == 0))
    {
        return 0;
    }

    rt_kprintf("usage: set-uv <voltage>|on|off|tog\r\n");
    return -1;
}

static int set_oc_cmd(int argc, char **argv)
{
    xt60_switch_t sw;
    float v;

    if (argc != 2)
    {
        rt_kprintf("usage: set-oc <current>|on|off|tog\r\n");
        return -1;
    }

    sw = parse_switch(argv[1]);
    if (xt60_app_set_oc_command(sw, 0.0f, RT_FALSE) == 0)
    {
        return 0;
    }
    if (parse_float(argv[1], &v) && (v > 0.0f) &&
        (xt60_app_set_oc_command(XT60_SWITCH_INVALID, v, RT_TRUE) == 0))
    {
        return 0;
    }

    rt_kprintf("usage: set-oc <current>|on|off|tog\r\n");
    return -1;
}

static int set_op_cmd(int argc, char **argv)
{
    xt60_switch_t sw;
    float v;

    if (argc != 2)
    {
        rt_kprintf("usage: set-op <power>|on|off|tog\r\n");
        return -1;
    }

    sw = parse_switch(argv[1]);
    if (xt60_app_set_op_command(sw, 0.0f, RT_FALSE) == 0)
    {
        return 0;
    }
    if (parse_float(argv[1], &v) && (v > 0.0f) &&
        (xt60_app_set_op_command(XT60_SWITCH_INVALID, v, RT_TRUE) == 0))
    {
        return 0;
    }

    rt_kprintf("usage: set-op <power>|on|off|tog\r\n");
    return -1;
}

static int record_cmd(int argc, char **argv)
{
    if ((argc != 2) || (xt60_app_record_command(argv[1]) != 0))
    {
        rt_kprintf("usage: record on|off|tog|clear\r\n");
        return -1;
    }

    return 0;
}

static int rotate_cmd(int argc, char **argv)
{
    if (argc != 1)
    {
        rt_kprintf("usage: rotate\r\n");
        return -1;
    }

    return xt60_app_rotate_command();
}

static int reset_cmd(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return xt60_app_reset_command();
}

static const xt60_cmd_entry_t g_xt60_cmds[] =
{
    {"power", power_cmd},
    {"set-uv", set_uv_cmd},
    {"set-oc", set_oc_cmd},
    {"set-op", set_op_cmd},
    {"record", record_cmd},
    {"rotate", rotate_cmd},
    {"reset", reset_cmd},
};

static const xt60_cmd_entry_t *find_command(const char *name)
{
    rt_size_t i;

    if (name == RT_NULL)
    {
        return RT_NULL;
    }

    for (i = 0; i < sizeof(g_xt60_cmds) / sizeof(g_xt60_cmds[0]); i++)
    {
        if (str_ieq(name, g_xt60_cmds[i].name))
        {
            return &g_xt60_cmds[i];
        }
    }

    return RT_NULL;
}

static int split_args(char *line, char **argv, int max_args)
{
    int argc = 0;
    char *p;

    if ((line == RT_NULL) || (argv == RT_NULL) || (max_args <= 0))
    {
        return 0;
    }

    p = line;
    while (*p != '\0')
    {
        while ((*p == ' ') || (*p == '\t'))
        {
            p++;
        }

        if (*p == '\0')
        {
            break;
        }

        if (argc >= max_args)
        {
            return argc;
        }

        argv[argc++] = p;
        while ((*p != '\0') && (*p != ' ') && (*p != '\t'))
        {
            p++;
        }

        if (*p == '\0')
        {
            break;
        }

        *p++ = '\0';
    }

    return argc;
}

int xt60_shell_execute_command_line(const char *line, rt_bool_t *not_found)
{
#if XT60_ENABLE_SHELL
    char exec_buf[XT60_PROTOCOL_LINE_MAX];
    char *argv[4];
    int argc;
    const xt60_cmd_entry_t *cmd;

    if (not_found != RT_NULL)
    {
        *not_found = RT_FALSE;
    }

    if (line == RT_NULL)
    {
        if (not_found != RT_NULL)
        {
            *not_found = RT_TRUE;
        }
        return -1;
    }

    rt_snprintf(exec_buf, sizeof(exec_buf), "%s", line);
    argc = split_args(exec_buf, argv, (int)(sizeof(argv) / sizeof(argv[0])));
    if (argc <= 0)
    {
        return -1;
    }

    cmd = find_command(argv[0]);
    if (cmd == RT_NULL)
    {
        if (not_found != RT_NULL)
        {
            *not_found = RT_TRUE;
        }
        return -1;
    }

    return cmd->handler(argc, argv);
#else
    if (not_found != RT_NULL)
    {
        *not_found = RT_TRUE;
    }
    (void)line;
    return -1;
#endif
}
