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
/*
 * iexpr.h
 *
 * ICODE structures
 */
#include <unordered_map>
#include <list>
#include <vector>
#include "ctypes.h"
#include <Floating.h>
#include "iblock.h"

#define F_VOL 1
#define F_NOVALUE 2
#define F_ADDR 4
#define F_COMPARE 8
#define F_STORE 16
#define F_SWITCHVALUE 32
#define F_OBJECT 64
#define F_INRETURN 128
#define F_NEEDEPILOG 256
#define F_RETURNREFBYVALUE 512
#define F_RETURNSTRUCTBYVALUE 1024
#define F_RETURNSTRUCTBYADDRESS 2048
#define F_RETURNSTRUCTNOADJUST 4096
#define F_NORETURNVALUE 8192

namespace Parser
{
struct sym;
struct Type;
struct expr;
enum class BasicType : int;
enum class StorageClass : int;
}  // namespace Parser

namespace Optimizer
{

struct SimpleSymbol;
struct SimpleExpression;
struct SimpleType;
struct SymbolManager
{
    static SimpleSymbol* Get(struct Parser::sym* sym, bool definingFunction = false);
    static SimpleSymbol* Test(struct Parser::sym* sym);
    static SimpleExpression* Get(struct Parser::expr* e);
    static e_scc_type Get(Parser::StorageClass storage_class);
    static SimpleType* Get(struct Parser::Type* tp);
    static st_type Get(Parser::BasicType type);
    static void clear();
    static SimpleSymbol* Get(const char* name);
    static void Put(SimpleSymbol* sym);
    static SimpleSymbol* Lookup(struct Parser::sym* old);
    static void Add(struct Parser::sym* old, SimpleSymbol* sym);

  private:
    static unsigned long long Key(struct Parser::sym* old);
    static SimpleSymbol* Make(struct Parser::sym* sym);
    static std::unordered_map<unsigned long long, SimpleSymbol*> symbols;
    static std::unordered_map<std::string, SimpleSymbol*> globalSymbols;
};

/*-------------------------------------------------------------------------*/

#define IM_LIVELEFT 1
#define IM_LIVERIGHT 2
#define IM_LIVEANS 4

#define TEMP_ANS 1
#define TEMP_LEFT 2
#define TEMP_RIGHT 4
/*-------------------------------------------------------------------------*/

/* constant node combinattions:
 * ic = prefix
 * l = int
 * r = real
 * i = imaginary
 * c = complex
 */
// clang-format off

    enum e_icmode {
        icnone, icnl, icnr, icni, icnc,
        icln, icll, iclr, icli, iclc,
        icrn, icrl, icrr, icri, icrc,
        icin, icil, icir, icii, icic,
        iccn, iccl, iccr, icci, iccc,
        ical, icla, icaa
    };
// clang-format on
struct caseptrs
{
    int label;
    long long id;
};
struct cases
{
    long long bottom;
    long long top;
    int count;
    struct caseptrs* ptrs;
};

typedef struct _storetemphash
{
    struct _storetemphash* next;
    struct _imode_* mem;
    struct _imode_* temp;
} STORETEMPHASH;

typedef struct
{
    struct _imode_* im;
    int size;
} CASTTEMP;
}  // namespace Optimizer
#include "iopt.h"
