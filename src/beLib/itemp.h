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

#pragma once

#include "iblock.h"

void diag(const char* fmt, ...);

namespace Optimizer
{
enum vop
{
    vo_top,
    vo_bottom,
    vo_constant
};
typedef struct _value_of
{
    enum vop type;
    IMODE* imode;
} VALUEOF;
typedef struct _im_list
{
    struct _im_list* next;
    IMODE* im;
} IMODELIST;

typedef struct _limit_uses
{
    struct _limit_uses* next;
    int order;
    QUAD* ins;
    unsigned char gosubLevel;
    int ansmode : 1;
} LIMIT_USES;
typedef struct _normlist
{
    struct _normlist* next;
    IMODE* value;
    int level;
} NORMLIST;
struct TempInfo
{
    struct quad* storesUses;
    // originally InstructionUsesSsa[] was a linked list; the first element of the list (last thing inserted)
    // was checked in rewritex86.cpp.   When I changed it to a set and used the QUAD address as the set element type
    // this became wrong but the results were sometimes erratic, which could cause builds to fail.
    // so we introduced this field to bring things back to the original stable condition.
    QUAD* instructionUsesLast;
    Optimizer::SimpleExpression* enode;
    IMODE* newname;
    IMODE* newnameind;
    //	int limitUseCount;
    LIMIT_USES* limitUses;
    Loop* variantLoop;
    VALUEOF value;
    IMODE* inductionReplacement;
    IMODE* copy;
    NORMLIST* currentNormal;
    int strengthRename;
    bool ptUIV;
    enum
    {
        P_UNKNOWN,
        P_PTR,
        P_REAL
    } ptrMode;
    int preSSATemp;
    int postSSATemp;
    int partition;
    int dfstOrder;
    int temp;
    int inductionLoop; /* 0 = none, else outermost enclosing loop */
    int oldInductionVar;
    unsigned usedAsAddress : 1;
    unsigned usedAsFloat : 1;
    unsigned visiteddfst : 1;
    unsigned expressionRoot : 1;
    unsigned cachedForLoad : 1;
    unsigned cachedForStore : 1;
    unsigned liveAcrossFunctionCall : 1;
    unsigned liveAcrossBlock : 1;
    unsigned inductionInitVar : 1;
    unsigned inUse : 1;
    unsigned termClear : 1;
    unsigned degreed : 1;
    unsigned ircinitial : 1;
    char size;
};
extern int tempCount, tempBottom, nextTemp;
extern std::vector<char> colors;
extern std::vector<bool> precolored;
extern std::vector<TempInfo*> tempInfo;

SimpleExpression* tempenode(void);
IMODE* tempreg(int size, int mode);

static int AllocatempOpt(int size1);
IMODE* InitTempOpt(int size1, int size2);
void cacheTempSymbol(SimpleSymbol* sym);
void InitTempInfo(void);
void CreateAssemblyTemps();
}  // namespace Optimizer
