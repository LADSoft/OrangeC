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

/* we are only doing local opts on temp variables.  At this point,
 * any variable that does not have its address taken is also made a temp
 * variable
 */
#include <cstdio>
#include <malloc.h>
#include <cstring>
#include "beinterfdefs.h"
#include "iblock.h"
#include "memory.h"
#include "irc.h"
#include "itemp.h"

namespace Optimizer
{
std::vector<QUAD*> InstructionDefinesSsa;
SimpleVector<FastList<QUAD*>> InstructionUsesSsa;
std::vector<Block*> BlockDefinesSsa;
SimpleVector<FastList<QUAD*>> instructionDefines;
SimpleVector<FastList<QUAD*>> instructionUses;
SimpleVector<FastList<Block*>> blockDefines;
static void insertDefines(QUAD* head, Block* b, int tnum)
{
    instructionDefines[tnum].push_back(head);
    blockDefines[tnum].push_back(b);
}
static void insertUses(QUAD* head, int dest)
{
    for (auto q : instructionUses[dest])
    {
        if (q == head)
            return;
    }
    instructionUses[dest].push_back(head);
}
void definesInfo(void)
{
    instructionDefines.clear();
    instructionDefines.resize(tempCount + 4000);
    blockDefines.clear();
    blockDefines.resize(tempCount + 4000);
    QUAD* head = intermed_head;
    Block* block = nullptr;
    while (head)
    {
        if (head->dc.opcode == i_block)
            block = head->block;
        if ((head->temps & TEMP_ANS) && head->ans->mode == i_direct)
        {
            int tnum = head->ans->offset->sp->i;
            insertDefines(head, block, tnum);
        }
        head = head->fwd;
    }
}
void usesInfo(void)
{
    instructionUses.clear();
    instructionUses.resize(tempCount);
    QUAD* head = intermed_head;
    while (head)
    {
        if ((head->temps & TEMP_ANS) && head->ans->mode == i_ind)
        {
            if (head->ans->offset)
                insertUses(head, head->ans->offset->sp->i);
            if (head->ans->offset2)
                insertUses(head, head->ans->offset2->sp->i);
        }
        if (head->temps & TEMP_LEFT)
        {
            if (head->dc.left->offset)
                insertUses(head, head->dc.left->offset->sp->i);
            if (head->dc.left->offset2)
                insertUses(head, head->dc.left->offset2->sp->i);
        }
        if (head->temps & TEMP_RIGHT)
        {
            if (head->dc.right->offset)
                insertUses(head, head->dc.right->offset->sp->i);
            if (head->dc.right->offset2)
                insertUses(head, head->dc.right->offset2->sp->i);
        }
        head = head->fwd;
    }
}
}  // namespace Optimizer
