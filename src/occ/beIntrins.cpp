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
#include <cstdlib>
#include <cstring>
#include <climits>
#include <unordered_map>
#include <functional>
#include "be.h"
#include "peep.h"
#include "gen.h"
#include "FNV_hash.h"
#include "occ.h"
#include "config.h"
#include "beinterfdefs.h"
#include "ioptimizer.h"
#include "OptUtils.h"
#include "iblock.h"

namespace occx86
{
namespace Util = OrangeC::Utils;
typedef bool (*BUILTIN)();

typedef struct builtins
{
    const char* name;
    BUILTIN func;
} BUILTINS;
#define PROTO(PROT, NAME, FUNC) bool FUNC();
#include "beIntrinsicProtos.h"
#define PROTO(PROT, NAME, FUNC) {#NAME, FUNC},
std::unordered_map<const char*, BUILTIN, Util::fnv1a64, Util::str_eql> builtin_map = {
#include "beIntrinsicProtos.h"
};

// This function moves the ZF flag to EAX, same method MSVC does, used for BSR and BSF from MSVC
// These do the same thing as CLZ and CTZ, but more direct
void promoteToBoolean(AMODE* addr)
{
    addr->length = ISZ_UCHAR;
    gen_code(op_setne, addr, nullptr);
}
bool handleBSR()
{
    AMODE* al = makedreg(EAX);
    AMODE* ecx = makedreg(ECX);
    ecx->mode = am_indisp;
    gen_code(op_bsr, makedreg(EAX), makedreg(EDX));
    gen_code(op_mov, ecx, makedreg(EAX));
    promoteToBoolean(al);
    return true;
}
bool handleBSF()
{
    AMODE* al = makedreg(EAX);
    AMODE* ecx = makedreg(ECX);
    ecx->mode = am_indisp;
    gen_code(op_bsf, makedreg(EAX), makedreg(EDX));
    gen_code(op_mov, ecx, makedreg(EAX));
    promoteToBoolean(al);
    return true;
}
bool handleINB()
{
    AMODE* dx = makedreg(EDX);
    AMODE* al = makedregSZ(EAX, ISZ_UCHAR);
    gen_code(op_mov, dx, makedreg(ECX));
    gen_code(op_in, al, dx);
    gen_code(op_movzx, makedreg(EAX), al);
    return true;
}
bool handleINW()
{
    AMODE* dx = makedreg(EDX);
    AMODE* ax = makedregSZ(EAX, ISZ_USHORT);
    gen_code(op_mov, dx, makedreg(ECX));
    gen_code(op_in, ax, dx);
    gen_code(op_movzx, makedreg(EAX), ax);
    return true;
}
bool handleIND()
{
    AMODE* dx = makedreg(EDX);
    AMODE* eax = makedreg(EAX);
    gen_code(op_mov, dx, makedreg(ECX));
    gen_code(op_in, eax, dx);
    return true;
}
bool handleOUTB()
{
    AMODE* al = makedregSZ(EAX, ISZ_UCHAR);
    AMODE* dx = makedregSZ(EDX, ISZ_USHORT);
    gen_code(op_mov, al, makedreg(EDX));
    gen_code(op_mov, dx, makedreg(ECX));
    gen_code(op_out, dx, al);
    return true;
}
bool handleOUTW()
{
    AMODE* dx = makedregSZ(EDX, ISZ_USHORT);
    gen_code(op_mov, makedreg(EAX), makedreg(EDX));
    gen_code(op_mov, dx, makedreg(ECX));
    gen_code(op_out, dx, makedregSZ(EAX, ISZ_USHORT));
    return true;
}
bool handleOUTD()
{
    AMODE* eax = makedreg(EAX);
    AMODE* dx = makedreg(EDX);
    dx->length = ISZ_USHORT;
    gen_code(op_mov, eax, makedreg(EDX));
    gen_code(op_mov, dx, makedreg(ECX));
    gen_code(op_out, dx, eax);
    return true;
}
bool handleROTL8()
{
    AMODE* cl = makedregSZ(ECX, ISZ_UCHAR);
    AMODE* al = makedregSZ(EAX, ISZ_UCHAR);
    gen_code(op_mov, al, cl);
    gen_code(op_mov, cl, makedregSZ(EDX, ISZ_UCHAR));
    gen_code(op_rol, al, cl);
    return true;
}
bool handleROTL16()
{
    AMODE* cl = makedregSZ(ECX, ISZ_UCHAR);
    gen_code(op_movzx, makedreg(EAX), cl);
    gen_code(op_mov, cl, makedregSZ(EDX, ISZ_UCHAR));
    gen_code(op_rol, makedregSZ(EAX, ISZ_USHORT), cl);
    return true;
}
bool handleROTR8()
{
    AMODE* cl = makedregSZ(ECX, ISZ_UCHAR);
    AMODE* al = makedregSZ(EAX, ISZ_UCHAR);
    gen_code(op_mov, al, cl);
    gen_code(op_mov, cl, makedregSZ(EDX, ISZ_UCHAR));
    gen_code(op_ror, al, cl);
    return true;
}
bool handleROTR16()
{
    AMODE* cl = makedregSZ(ECX, ISZ_UCHAR);
    gen_code(op_movzx, makedreg(EAX), cl);
    gen_code(op_mov, cl, makedregSZ(EDX, ISZ_UCHAR));
    gen_code(op_ror, makedregSZ(EAX, ISZ_USHORT), cl);
    return true;
}
bool handleROTL()
{
    gen_code(op_xchg, makedreg(EAX), makedreg(EDX));
    gen_code(op_xchg, makedreg(EAX), makedreg(ECX));
    gen_code(op_rol, makedreg(EAX), makedregSZ(ECX, ISZ_UCHAR));
    return true;
}
bool handleROTR()
{
    gen_code(op_xchg, makedreg(EAX), makedreg(EDX));
    gen_code(op_xchg, makedreg(EAX), makedreg(ECX));
    gen_code(op_ror, makedreg(EAX), makedregSZ(ECX, ISZ_UCHAR));
    return true;
}
bool handleCTZ()
{
    gen_code(op_bsf, makedreg(EAX), makedreg(ECX));
    return true;
}
bool handleCLZ()
{
    gen_code(op_bsr, makedreg(EAX), makedreg(ECX));
    gen_code(op_xor, makedreg(EAX), aimmed(31));
    return true;
}
bool handleBSWAP16()
{
    gen_code(op_mov, makedreg(EAX), makedreg(ECX));
    AMODE* al = makedregSZ(EAX, ISZ_UCHAR);
    AMODE* ah = makedregSZ(EAX + 4, ISZ_UCHAR);
    gen_code(op_xchg, al, ah);
    return true;
}
bool handleBSWAP32()
{
    gen_code(op_mov, makedreg(EAX), makedreg(ECX));
    gen_code(op_bswap, makedreg(EAX), nullptr);  // slow, but...
    return true;
}
bool handleBSWAP64()
{
    gen_code(op_mov, makedreg(EAX), makedreg(EDX));
    gen_code(op_mov, makedreg(EDX), makedreg(ECX));
    gen_code(op_bswap, makedreg(EAX), nullptr);
    gen_code(op_bswap, makedreg(EDX), nullptr);
    return true;
}
bool handlePAUSE()
{
    gen_code(op_pause, nullptr, nullptr);
    return true;
}
bool handleVASTART()
{
    AMODE* apcx = makedreg(ECX);
    apcx->mode = am_indisp;
    AMODE* ap = aimmed(Optimizer::currentFunction->ellipsePos + (Optimizer::noStackFrame ? 0 : 4));
    ap->preg = Optimizer::noStackFrame ? ESP : EBP;
    ap->mode = am_indisp;
    gen_code(op_lea, makedreg(EAX), ap);
    gen_code(op_mov, apcx, makedreg(EAX));
    return true;
}
bool handleVAARG()
{
    AMODE* ap = makedreg(ECX);
    ap->mode = am_indisp;
    gen_code(op_mov, makedreg(EAX), ap);
    gen_code(op_add, makedreg(EDX), makedreg(EAX));
    gen_code(op_mov, ap, makedreg(EDX));
    return true;
}
bool handleCPUID(AMODE* cx_init)
{
    AMODE* ax = makedreg(EAX);
    AMODE* bx = makedreg(EBX);
    AMODE* cx = makedreg(ECX);
    AMODE* dx = makedreg(EDX);
    AMODE* si = makedreg(ESI);
    AMODE* siind = makedreg(ESI);
    siind->mode = am_indisp;

    gen_code(op_push, bx, nullptr);
    gen_code(op_push, si, nullptr);
    gen_code(op_mov, ax, dx);
    gen_code(op_mov, si, cx);
    gen_code(op_mov, cx, cx_init);
    gen_code(op_cpuid, nullptr, nullptr);
    gen_code(op_mov, siind, ax);
    siind = makedreg(ESI);
    siind->mode = am_indisp;
    siind->offset = Optimizer::simpleIntNode(Optimizer::se_i, 4);
    gen_code(op_mov, siind, bx);
    siind = makedreg(ESI);
    siind->mode = am_indisp;
    siind->offset = Optimizer::simpleIntNode(Optimizer::se_i, 8);
    gen_code(op_mov, siind, cx);
    siind = makedreg(ESI);
    siind->mode = am_indisp;
    siind->offset = Optimizer::simpleIntNode(Optimizer::se_i, 12);
    gen_code(op_mov, siind, dx);

    gen_code(op_pop, si, nullptr);
    gen_code(op_pop, bx, nullptr);
    return true;
}
bool handleCPUID() { return handleCPUID(aimmed(0)); }
bool handleCPUIDEX()
{
    auto ebp = makedreg(EBP);
    auto subfunction = makedreg(EBP);
    subfunction->mode = am_indisp;
    subfunction->offset = Optimizer::simpleIntNode(Optimizer::se_i, 4);
    gen_code(op_push, ebp, nullptr);
    gen_code(op_mov, ebp, makedreg(ESP));
    auto rv = handleCPUID(subfunction);
    gen_code(op_pop, ebp, nullptr);
    return rv;
}
// for __fastcall, first arg is in ECX, second arg is in EDX
// more args will be pushed on the stack, but if you do that you have to leave them there so they can get cleaned up properly.
//
// as always return a value in EAX
//
bool BackendIntrinsic(Optimizer::QUAD* q)
{
    const char* name = q->dc.left->offset->sp->name;
    auto thing = builtin_map.find(name);
    if (thing != builtin_map.end())
    {
        return thing->second();
    }
    return false;
}
}  // namespace occx86
