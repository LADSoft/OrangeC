/* Software License Agreement
 *
 *     Copyright(C) 1994-2026 David Lindauer, (LADSoft)
 *
 *     This file is part of the Orange C Compiler package.
 *
 *     The Orange C Compiler package is free software: you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation, either version 3 of the License, or
 *     (at your option) any later version.
 *
 *     The Orange C Compiler package is distributed in the hope that it will be useful,
 *     but WITHOUT ANY WARRANTY; without even the implied warranty of
 *     MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *     GNU General Public License for more details.
 *
 *     You should have received a copy of the GNU General Public License
 *     along with Orange C.  If not, see <http://www.gnu.org/licenses/>.
 *
 *     contact information:
 *         email: TouchStone222@runbox.com <David Lindauer>
 *
 *
 */

#include <cstdio>
#include <malloc.h>
#include <cstring>
#include <climits>
#include "beinterfdefs.h"
#include <cstdarg>
#include <map>
#include "ildata.h"
#include "memory.h"
#include "iblock.h"
#include "Utils.h"
#include <unordered_set>
#include <algorithm>

namespace Optimizer
{

static void write_llong(char* dest, int len, unsigned long long val)
{
    char obuf[256], *p = obuf + sizeof(obuf);
    *--p = 0;
    if (val)
    {
        while (val)
        {
            unsigned aa = val % 10;
            *--p = '0' + aa;
            val = val / 10;
        }
    }
    else
    {
        *--p = '0';
    }
    Utils::StrCat(dest, len, p);
}
static void write_int(char* dest, int len, unsigned val)
{
    char obuf[256], *p = obuf + sizeof(obuf);
    *--p = 0;
    if (val)
    {
        while (val)
        {
            unsigned aa = val % 10;
            *--p = '0' + aa;
            val = val / 10;
        }
    }
    else
    {
        *--p = '0';
    }
    Utils::StrCat(dest, len, p);
}
void my_sprintf(char* dest, int len, const char* fmt, ...)
{
    const char* in = fmt;
    if (len <= 0)
        return;
    dest[0] = '\0';
    va_list aa;
    va_start(aa, fmt);
    while (*fmt)
    {
        const char* q = strchr(fmt, '%');
        if (!q)
            q = fmt + strlen(fmt);
        int l = strlen(dest);
        while (fmt < q && len - l > 1)
        {
            dest[l++] = *fmt++;
        }
        dest[l] = '\0';
        if (*fmt)
        {
            fmt++;
            switch (*fmt++)
            {
                unsigned long long val;
                unsigned val1;
                char* str;
                case 'l':
                    fmt++;
                    if (*fmt == 'l')
                    {
                        // long long
                        fmt++;
                        if (*fmt == 'd' || *fmt == 'u')
                            fmt++;
                        val = va_arg(aa, unsigned long long);
                        write_llong(dest, len, val);
                        break;
                    }
                    if (*fmt == 'd' || *fmt == 'u')
                        fmt++;
                    val1 = va_arg(aa, unsigned);
                    write_int(dest, len, val1);
                    break;
                case 'd':
                case 'u':
                    val1 = va_arg(aa, unsigned);
                    write_int(dest, len, val1);
                    break;
                case 'c':
                    val1 = va_arg(aa, unsigned);
                    l = strlen(dest);
                    if (len - l >= 2)
                    {

                        dest[l++] = val1;
                        dest[l] = '\0';
                    }
                    break;
                case 's':
                    str = va_arg(aa, char*);
                    Utils::StrCat(dest, len, str);
                    break;
                default:
                    fmt++;
                    break;
            }
        }
    }
    va_end(aa);
}

}  // namespace Optimizer
