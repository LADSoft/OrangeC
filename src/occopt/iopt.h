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

/*
 * iopt.h
 *
 * icode optimization structures
 */

#pragma once

#include <set>
#include <list>
#define DUMP_GCSE_INFO

#define BITINTBITS (8 * sizeof(BITINT))

namespace Optimizer
{
struct Loop;
/*
 * basic blocks are kept in this type of structure
 * and marked with an i_block inn the icode
 */
#define BLOCKLIST_VISITED 1

typedef struct _pressure
{
    short floating;
    short cfloating;
    short address;
    short data;
    short ldata;
} PRESSURE;
typedef struct usesStrength
{
    struct _imode_* multiplier;
    int strengthName;
} USES_STRENGTH;

typedef struct copieshash
{
    struct copiesshash* next;
    struct quad* ins;
} COPIESHASH;

typedef struct _exceedPressure
{
    struct _exceedPressure* next;
    Loop* l;
    int prio;
} EXCEED_PRESSURE;

}  // namespace Optimizer