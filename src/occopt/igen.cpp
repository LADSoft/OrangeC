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
 * the DAG handling assumes that Optimizer::IMODE's that describe the same temps have
 * equivalent addresses, e.g. they are the same object.
 *
 */
#include <cstdio>
#include <malloc.h>
#include <cstring>
#include "ioptimizer.h"
#include "beinterfdefs.h"
#include "config.h"
#include "igen.h"
#include "ilcse.h"
#include "memory.h"
#include "ilocal.h"
#include "OptUtils.h"
#include "iflowgraph.h"
#include "itemp.h"
#include "iblock.h"

#define DOING_LCSE

namespace Optimizer
{

Optimizer::QUAD *intermed_head, *intermed_tail;

void gen_nodag(enum i_ops op, Optimizer::IMODE* res, Optimizer::IMODE* left, Optimizer::IMODE* right);

/*
 * intermed code poitners
 */
void gen_label(int labno)
/*
 *      add a compiler generated label to the intermediate list.
 */
{
    Optimizer::QUAD* newQuad;
    if (labno < 0)
        diag("gen_label: uncompensatedlabel");
    flush_dag();
    if (intermed_tail->dc.opcode != i_block)
        addblock(i_label);
    newQuad = Allocate<Optimizer::QUAD>();
    newQuad->dc.opcode = i_label;
    newQuad->dc.v.label = labno;
    add_intermed(newQuad);
}
/*-------------------------------------------------------------------------*/

Optimizer::QUAD* gen_icode_with_conflict(enum i_ops op, Optimizer::IMODE* res, Optimizer::IMODE* left, Optimizer::IMODE* right,
                                         bool conflicting, bool atomic)
/*
 *      generate a code sequence into the peep list.
 */
{
    Optimizer::QUAD* newQuad;
    if (right && right->mode == i_immed && right->size != left->size)
    {
        if (op != i_lsl && op != i_asr && op != i_lsr)
        {
            Optimizer::IMODE* newRight = Allocate<Optimizer::IMODE>();
            *newRight = *right;
            right = newRight;
            right->size = left->size;
        }
    }
    switch (op)
    {
        case i_ret:
        case i_rett:
        case i_computedgoto:
        case i_gosub:
            flush_dag();
            break;
        default:
            break;
    }
    newQuad = Allocate<Optimizer::QUAD>();
    newQuad->genConflict = conflicting;
    newQuad->dc.opcode = op;
    newQuad->dc.left = left;
    newQuad->dc.right = right;
    newQuad->ans = res;
    if (atomic)
    {
        newQuad->atomic = true;
    }
    newQuad = add_dag(newQuad);
    if (left && left->runtimeData)
    {
        newQuad->runtimeData = left->runtimeData;
        left->runtimeData = nullptr;
        newQuad->runtimeData->asStore = left->mode == i_immed;
    }
    else if (res && res->runtimeData)
    {
        newQuad->runtimeData = res->runtimeData;
        newQuad->runtimeData->asStore = true;
        res->runtimeData = nullptr;
    }
    switch (op)
    {
        case i_computedgoto:
            currentBlock->head->moveBarrier = true;
            flush_dag();
            break;
        case i_ret:
        case i_rett:
            flush_dag();
            break;
        default:
            break;
    }
    return newQuad;
}
Optimizer::QUAD* gen_icode(enum i_ops op, Optimizer::IMODE* res, Optimizer::IMODE* left, Optimizer::IMODE* right)
{
    return gen_icode_with_conflict(op, res, left, right, false);
}
QUAD* gen_icode_with_atomic(enum i_ops op, IMODE* res, IMODE* left, IMODE* right)
{
    return gen_icode_with_conflict(op, res, left, right, false, true);
}

/*-------------------------------------------------------------------------*/

void gen_iiconst(Optimizer::IMODE* res, long long val)
/*
 *      generate an integer constant sequence into the peep list.
 */
{
    Optimizer::QUAD* newQuad;
    Optimizer::IMODE* left = make_immed(ISZ_UINT, val);
    newQuad = Allocate<Optimizer::QUAD>();
    newQuad->dc.opcode = i_assn;
    newQuad->ans = res;
    newQuad->dc.left = left;
    add_dag(newQuad);
}

/*-------------------------------------------------------------------------*/

void gen_ifconst(Optimizer::IMODE* res, FPF val)
/*
 *      generate an integer constant sequence into the peep list.
 */
{
    Optimizer::QUAD* newQuad;
    newQuad = Allocate<Optimizer::QUAD>();
    newQuad->dc.opcode = i_fcon;
    newQuad->dc.v.f = val;
    newQuad->ans = res;
    add_dag(newQuad);
}

/*-------------------------------------------------------------------------*/

void gen_igoto(enum i_ops op, long label)
/*
 *      generate a code sequence into the peep list.
 */
{
    Optimizer::QUAD* newQuad;
    flush_dag();
    newQuad = Allocate<Optimizer::QUAD>();
    newQuad->dc.opcode = op;
    newQuad->dc.left = newQuad->dc.right = newQuad->ans = 0;
    newQuad->dc.v.label = label;
    add_intermed(newQuad);
}

/*-------------------------------------------------------------------------*/

void gen_data(int val)
{
    Optimizer::QUAD* newQuad;
    flush_dag();
    newQuad = Allocate<Optimizer::QUAD>();
    newQuad->dc.opcode = i_genword;
    newQuad->dc.left = newQuad->dc.right = newQuad->ans = 0;
    newQuad->dc.v.label = val;
    add_intermed(newQuad);
}

/*-------------------------------------------------------------------------*/

void gen_icgoto(enum i_ops op, long label, Optimizer::IMODE* left, Optimizer::IMODE* right)
/*
 *      generate a code sequence into the peep list.
 */
{
    Optimizer::QUAD* newQuad;
    if (right && right->mode == i_immed /*&& right->size == ISZ_NONE*/)
        right->size = left->size;

    newQuad = Allocate<Optimizer::QUAD>();
    newQuad->dc.opcode = op;
    newQuad->dc.left = left;
    newQuad->dc.right = right;
    newQuad->ans = 0;
    newQuad->dc.v.label = label;
    add_dag(newQuad);
    flush_dag();
    addblock(op);
}

/*-------------------------------------------------------------------------*/

Optimizer::QUAD* gen_igosub(enum i_ops op, Optimizer::IMODE* left)
/*
 *      generate a code sequence into the peep list.
 */
{
    Optimizer::QUAD* newQuad;

    newQuad = Allocate<Optimizer::QUAD>();
    newQuad->dc.opcode = op;
    newQuad->dc.left = left;
    newQuad->dc.right = 0;
    newQuad->ans = 0;
    newQuad->dc.v.label = 0;
    add_dag(newQuad);
    flush_dag();
    return intermed_tail;
}

/*-------------------------------------------------------------------------*/

void gen_icode2(enum i_ops op, Optimizer::IMODE* res, Optimizer::IMODE* left, Optimizer::IMODE* right, int label)
/*
 *      generate a code sequence into the peep list.
 *		only being used for switches
 */
{
    Optimizer::QUAD* newQuad;
    newQuad = Allocate<Optimizer::QUAD>();
    newQuad->dc.opcode = op;
    newQuad->dc.left = left;
    newQuad->dc.right = right;
    newQuad->ans = res;
    newQuad->dc.v.label = label;
    add_intermed(newQuad);
}

/*-------------------------------------------------------------------------*/

void gen_line(LINEDATA* data)
/*
 * generate a line number statement
 */
{
    Optimizer::QUAD* newQuad;
    if (data == 0)
        return;
    newQuad = Allocate<Optimizer::QUAD>();
    newQuad->dc.opcode = i_line;
    newQuad->dc.left = (Optimizer::IMODE*)data; /* text */
    add_intermed(newQuad);
}

/*-------------------------------------------------------------------------*/

/*-------------------------------------------------------------------------*/

void gen_nodag(enum i_ops op, Optimizer::IMODE* res, Optimizer::IMODE* left, Optimizer::IMODE* right)
/*
 *      generate a code sequence into the peep list.
 */
{
    Optimizer::QUAD* newQuad;
    newQuad = Allocate<Optimizer::QUAD>();
    newQuad->dc.opcode = op;
    newQuad->dc.left = left;
    newQuad->dc.right = right;
    newQuad->ans = res;
    add_intermed(newQuad);
}
}  // namespace Optimizer
