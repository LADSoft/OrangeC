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

#define ICD_QUITEARLY 0x80000000
#define ICD_OCP (1 | ICD_QUITEARLY)
#define ICD_STAYSSA (2 | ICD_QUITEARLY)

#define OPT_BYTECOMPARE 0x10000
#define OPT_REVERSESTORE 0x20000
#define OPT_REVERSEPARAM 0x40000
#define OPT_ARGSTRUCTREF 0x80000
#define OPT_EXPANDSWITCH 0x100000
#define OPT_THUNKRETVAL 0x200000
#define OPT_PUSHADDR 0x400000
#define OPT_PUSHIMM 0x800000

namespace Optimizer
{
void peepini(void);
void weed_goto(void);
void KillLabeledGoto(Block* b, QUAD* head);
void KillJumpover(Block* b, QUAD* head);
void peep_icode(bool branches, bool dontOptimizeFunction);
}  // namespace Optimizer
