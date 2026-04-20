#ifndef XT60_SHELL_H
#define XT60_SHELL_H

#include <rtthread.h>

int xt60_shell_execute_command_line(const char *line, rt_bool_t *not_found);

#endif
