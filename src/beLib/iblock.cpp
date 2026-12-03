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
 * iblock.c
 *
 * find blocks and do LCSE optimization.  Subroutine calls end blocks;
 * this allows the pointer analysis and GCSE routines to find a wider
 * range of CSEs.  LCSE pass creates lots of dead variables so,
 * we need another optimization to get rid of these later...
 *
 * the DAG handling assumes that IMODE's that describe the same temps have
 * equivalent addresses, e.g. they are the same object.
 *
 */
#include <cstdio>
#include <malloc.h>
#include <cstring>
#include <unordered_map>
#include "iblock.h"
#include "memory.h"
#include "beinterfdefs.h"
#include "itemp.h"
#include "idefines.h"
#include "ildata.h"

namespace Optimizer
{
extern ARCH_ASM* chosenAssembler;
SimpleSymbol* currentFunction;
std::vector<Block*> blockArray;

int blockCount;
Block* currentBlock;

/*-------------------------------------------------------------------------*/

void add_intermed(Optimizer::QUAD* newQuad)
/*
 *      add the icode quad to the icode list
 */
{
    switch (newQuad->dc.opcode)
    {
        case i_line:
        case i_dbgblock:
        case i_dbgblockend:
        case i_varstart:
        case i_func:
            newQuad->ignoreMe = true;
            break;
        case i_inlineasm:
            break;
        default:
            if (newQuad->dc.left && newQuad->dc.left->runtimeData)
            {
                newQuad->runtimeData = newQuad->dc.left->runtimeData;
                newQuad->dc.left->runtimeData = nullptr;
                newQuad->runtimeData->asStore = newQuad->dc.left->mode == i_immed;
            }
            else if (newQuad->ans && newQuad->ans->runtimeData)
            {
                newQuad->runtimeData = newQuad->ans->runtimeData;
                newQuad->runtimeData->asStore = true;
                newQuad->ans->runtimeData = nullptr;
            }
            break;
    };
    if (intermed_head == 0)
    {
        intermed_head = intermed_tail = newQuad;
        newQuad->fwd = 0;
        newQuad->back = 0;
        if (newQuad->dc.opcode != i_block)
            currentBlock = nullptr;
    }
    else
    {
        newQuad->fwd = 0;
        newQuad->back = intermed_tail;
        intermed_tail->fwd = newQuad;
        intermed_tail = newQuad;
    }
    newQuad->block = currentBlock;
    Parser::IncrementQuadCount();
}
/*-------------------------------------------------------------------------*/
Block* NewBlock(void)
{
    if (blockCount == 0)
    {
        blockArray.clear();
    }
    if (blockCount >= blockArray.size())
    {
        blockArray.resize(blockCount + 1000);
    }
    Block* block = Allocate<Block>();
    block->blocknum = blockCount++;
    blockArray[blockCount - 1] = block;
    currentBlock = block;
    return block;
}
void addblock(int val)
/*
 * create a block
 */
{
    BLOCKLIST* list;

    Optimizer::QUAD* q;
    if (blockCount)
    {
        currentBlock->tail = intermed_tail;
    }
    switch (val)
    {
        case i_ret:
        case i_rett:
            return;
    }

    /* block statement gets included */
    q = Allocate<Optimizer::QUAD>();
    q->dc.opcode = i_block;
    q->ans = q->dc.right = 0;
    q->dc.v.label = blockCount;
    add_intermed(q);
    /* now make a basic block and add to the blocklist */
    auto block = NewBlock();
    block->head = intermed_tail;
    block->tail = intermed_tail;
    q->block = block;
}

void CreateTempsAndBlocks(FunctionData* fd)
{
    blockArray.clear();
    blockArray.resize(blockCount + 1000);
    for (auto im : fd->imodeList)
    {
        if (im->offset)
        {
            switch (im->offset->type)
            {
                case se_const:
                case se_absolute:
                case se_auto:
                case se_global:
                case se_threadlocal:
                case se_pc:
                case se_structelem:
                case se_tempref:
                    switch (im->mode)
                    {
                        case i_immed:
                            im->offset->sp->imaddress = im;
                            break;
                        case i_direct:
                            im->offset->sp->imvalue = im;
                            break;
                        case i_ind: {
                            IMODELIST* iml = Allocate<IMODELIST>();
                            iml->next = im->offset->sp->imind;
                            iml->im = im;
                            im->offset->sp->imind = iml;
                        }
                        break;
                    }
            }
        }
    }
    for (auto q = fd->instructionList; q; q = q->fwd)
    {
        if (q->dc.opcode == i_block)
        {
            blockArray[q->dc.v.label] = q->block;
        }
    }
}

void RemoveFromUses(Optimizer::QUAD* ins, int tnum)
{
    auto& s = InstructionUsesSsa[tnum];
    s.remove(ins);
}
void InsertUses(Optimizer::QUAD* ins, int tnum)
{
    InstructionUsesSsa[tnum].push_front(ins);
    tempInfo[tnum]->instructionUsesLast = ins;
}
void RemoveInstruction(Optimizer::QUAD* ins)
{
    if (ins->dc.opcode == i_assn && ins->dc.left->retval && architecture != ARCHITECTURE_MSIL)
    {
        // this is so we can inform the backend that the store is gone, e.g. so any fstp will not disappear entirely
        Optimizer::QUAD* find = ins->back;
        while (find->dc.opcode != i_block && find->dc.opcode != i_gosub)
            find = find->back;
        if (find->dc.opcode == i_gosub)
            find->novalue = ins->dc.left->size;
    }
    switch (ins->dc.opcode)
    {
        case i_dbgblock:
        case i_dbgblockend:
        case i_varstart:
        case i_func:
        case i_label:
        case i_expressiontag:
            return;
        default:
            break;
    }
    if (ins->block->head == ins)
        return;
    if (ins->block->tail == ins)
        ins->block->tail = ins->back;
    ins->back->fwd = ins->fwd;
    if (ins->fwd)
        ins->fwd->back = ins->back;
    if (ins->dc.opcode == i_phi)
    {
        PHIDATA* pd = ins->dc.v.phi;
        struct _phiblock* pb = pd->temps;
        InstructionDefinesSsa[pd->T0] = nullptr;
        while (pb)
        {
            RemoveFromUses(ins, pb->Tn);
            pb = pb->next;
        }
    }
    else
    {
        if (ins->temps & TEMP_ANS)
        {
            int tnum = ins->ans->offset->sp->i;
            if (ins->ans->mode == i_direct)
            {
                InstructionDefinesSsa[tnum] = nullptr;
            }
            else
            {
                if (ins->ans->offset)
                    RemoveFromUses(ins, tnum);
                if (ins->ans->offset2)
                    RemoveFromUses(ins, ins->ans->offset2->sp->i);
            }
        }
        if (ins->temps & TEMP_LEFT)
        {
            if (ins->dc.left->offset)
                RemoveFromUses(ins, ins->dc.left->offset->sp->i);
            if (ins->dc.left->offset2)
                RemoveFromUses(ins, ins->dc.left->offset2->sp->i);
        }
        if (ins->temps & TEMP_RIGHT)
        {
            if (ins->dc.right->offset)
                RemoveFromUses(ins, ins->dc.right->offset->sp->i);
            if (ins->dc.right->offset2)
                RemoveFromUses(ins, ins->dc.right->offset2->sp->i);
        }
    }
}
void InsertInstruction(Optimizer::QUAD* before, Optimizer::QUAD* ins)
{
    ins->block = before->block;
    if (before->fwd && before->fwd->dc.opcode == i_skipcompare)
        if (before->fwd->dc.v.label)
            before = before->fwd;
    ins->fwd = before->fwd;
    ins->back = before;
    if (before->fwd)
        before->fwd->back = ins;
    before->fwd = ins;
    if (ins->back == ins->block->tail)
        ins->block->tail = ins;
    if (ins->dc.opcode == i_phi)
    {
        PHIDATA* pd = ins->dc.v.phi;
        struct _phiblock* pb = pd->temps;
        InstructionDefinesSsa[pd->T0] = ins;
        while (pb)
        {
            InsertUses(ins, pb->Tn);
            pb = pb->next;
        }
    }
    else
    {
        ins->temps = 0;
        if (ins->ans && ((ins->ans->offset && ins->ans->offset->type == Optimizer::se_tempref) || ins->ans->offset2))
        {
            ins->temps |= TEMP_ANS;
            if (ins->ans->mode == i_direct)
            {
                InstructionDefinesSsa[ins->ans->offset->sp->i] = ins;
            }
            else
            {
                if (ins->ans->offset)
                    InsertUses(ins, ins->ans->offset->sp->i);
                if (ins->ans->offset2)
                    InsertUses(ins, ins->ans->offset2->sp->i);
            }
        }
        if (ins->dc.left &&
            ((ins->dc.left->offset && ins->dc.left->offset->type == Optimizer::se_tempref) || ins->dc.left->offset2))
        {
            if (!ins->dc.left->retval)
                ins->temps |= TEMP_LEFT;
            if (ins->dc.left->offset)
                InsertUses(ins, ins->dc.left->offset->sp->i);
            if (ins->dc.left->offset2)
                InsertUses(ins, ins->dc.left->offset2->sp->i);
        }
        if (ins->dc.right && ins->dc.right->offset && ins->dc.right->offset->type == Optimizer::se_tempref)
        {
            if (!ins->dc.right->retval)
                ins->temps |= TEMP_RIGHT;
            if (ins->dc.right->offset)
                InsertUses(ins, ins->dc.right->offset->sp->i);
            if (ins->dc.right->offset2)
                InsertUses(ins, ins->dc.right->offset2->sp->i);
        }
    }
}
int sizeFromISZ(int isz)
{
    ARCH_SIZING* p = Optimizer::chosenAssembler->arch->type_sizes;
    switch (isz)
    {
        case ISZ_U16:
            return 2;
        case ISZ_U32:
            return 4;
        case ISZ_BIT:
            return 0;
        case ISZ_UCHAR:
        case -ISZ_UCHAR:
            return p->a_char;
        case ISZ_BOOLEAN:
            return p->a_bool;
        case ISZ_USHORT:
        case -ISZ_USHORT:
            return p->a_short;
        case ISZ_WCHAR:
            return p->a_wchar_t;
        case ISZ_ULONG:
        case -ISZ_ULONG:
            return p->a_long;
        case ISZ_ULONGLONG:
        case -ISZ_ULONGLONG:
            return p->a_longlong;
        case ISZ_UINT:
        case -ISZ_UINT:
        case ISZ_UNATIVE:
        case -ISZ_UNATIVE:
            return p->a_int;
            /*        case ISZ_ENUM:*/
            /*            return p->a_enum;*/
        case ISZ_ADDR:
        case ISZ_STRING:
        case ISZ_OBJECT:
            return p->a_addr;
        case ISZ_SEG:
            return p->a_farseg;
        case ISZ_FARPTR:
            return p->a_farptr;
        case ISZ_FLOAT:
        case ISZ_IFLOAT:
            return p->a_float;
        case ISZ_DOUBLE:
        case ISZ_IDOUBLE:
            return p->a_double;
        case ISZ_LDOUBLE:
        case ISZ_ILDOUBLE:
            return p->a_longdouble;
        case ISZ_CFLOAT:
            return (p->a_float + p->a_fcomplexpad) * 2;
        case ISZ_CDOUBLE:
            return (p->a_double + p->a_rcomplexpad) * 2;
        case ISZ_CLDOUBLE:
            return (p->a_longdouble + p->a_lrcomplexpad) * 2;
        default:
            return 1;
    }
}
int alignFromISZ(int isz)
{
    ARCH_SIZING* p = Optimizer::chosenAssembler->arch->type_align;
    switch (isz)
    {
        case ISZ_U16:
            return 2;
        case ISZ_U32:
            return 4;
        case ISZ_BIT:
            return 0;
        case ISZ_UCHAR:
        case -ISZ_UCHAR:
            return p->a_char;
        case ISZ_BOOLEAN:
            return p->a_bool;
        case ISZ_USHORT:
        case -ISZ_USHORT:
            return p->a_short;
        case ISZ_WCHAR:
            return p->a_wchar_t;
        case ISZ_ULONG:
        case -ISZ_ULONG:
            return p->a_long;
        case ISZ_ULONGLONG:
        case -ISZ_ULONGLONG:
            return p->a_longlong;
        case ISZ_UINT:
        case -ISZ_UINT:
        case ISZ_UNATIVE:
        case -ISZ_UNATIVE:
            return p->a_int;
            /*        case ISZ_ENUM:*/
            /*            return p->a_enum;*/
        case ISZ_ADDR:
        case ISZ_STRING:
        case ISZ_OBJECT:
            return p->a_addr;
        case ISZ_SEG:
            return p->a_farseg;
        case ISZ_FARPTR:
            return p->a_farptr;
        case ISZ_FLOAT:
        case ISZ_IFLOAT:
            return p->a_float;
        case ISZ_DOUBLE:
        case ISZ_IDOUBLE:
            return p->a_double;
        case ISZ_LDOUBLE:
        case ISZ_ILDOUBLE:
            return p->a_longdouble;
        case ISZ_CFLOAT:
            return (p->a_float + p->a_fcomplexpad) * 2;
        case ISZ_CDOUBLE:
            return (p->a_double + p->a_rcomplexpad) * 2;
        case ISZ_CLDOUBLE:
            return (p->a_longdouble + p->a_lrcomplexpad) * 2;
        default:
            return 1;
    }
}
int needsAtomicLockFromISZ(int isz)
{
    ARCH_SIZING* p = Optimizer::chosenAssembler->arch->type_needsLock;
    switch (isz)
    {
        case ISZ_U16:
            return 0;
        case ISZ_U32:
            return 0;
        case ISZ_BIT:
            return 0;
        case ISZ_UCHAR:
        case -ISZ_UCHAR:
            return p->a_char;
        case ISZ_BOOLEAN:
            return p->a_bool;
        case ISZ_USHORT:
        case -ISZ_USHORT:
            return p->a_short;
        case ISZ_WCHAR:
            return p->a_wchar_t;
        case ISZ_ULONG:
        case -ISZ_ULONG:
            return p->a_long;
        case ISZ_ULONGLONG:
        case -ISZ_ULONGLONG:
            return p->a_longlong;
        case ISZ_UINT:
        case -ISZ_UINT:
        case ISZ_UNATIVE:
        case -ISZ_UNATIVE:
            return p->a_int;
            /*        case ISZ_ENUM:*/
            /*            return p->a_enum;*/
        case ISZ_ADDR:
        case ISZ_STRING:
        case ISZ_OBJECT:
            return p->a_addr;
        case ISZ_SEG:
            return p->a_farseg;
        case ISZ_FARPTR:
            return p->a_farptr;
        case ISZ_FLOAT:
        case ISZ_IFLOAT:
            return p->a_float;
        case ISZ_DOUBLE:
        case ISZ_IDOUBLE:
            return p->a_double;
        case ISZ_LDOUBLE:
        case ISZ_ILDOUBLE:
            return p->a_longdouble;
        case ISZ_CFLOAT:
            return 1;
        case ISZ_CDOUBLE:
            return 1;
        case ISZ_CLDOUBLE:
            return 1;
        default:
            return 1;
    }
}
}  // namespace Optimizer
