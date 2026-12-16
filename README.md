# QuarticC (C⁴/C^4)

### The 4th Evolution of C

```qc
#include <stdint.h>
#include <stdio.h>
concept Unsigned {
    all_of(Proving p) {
        `is_unsigned(p);
    }
}
struct Register<T(proves Unsigned:)> {
    volatile T value;
};
uint32_t proves Unsigned;
enum Error {
    _;
    NoValue;
}
type Res = uint32_t | Error;
Res getValue(Register<uint32_t> r) {
    comptime if (`has_field(Register<uint32_t>, "value")) {
        return r.value;
    } else {
        return Error.NoValue;
    }
}
uint32_t crc32(uint8_t *data, addr_t length) {
    uint32_t crc = 0xFFFFFFFF;
    for (addr_t i = 0; i < length; i++) {
        crc ^= data[i];
        for (int j = 0; j < 8; j++)
        {
            if (crc & 1) crc = (crc >> 1) ^ 0xEDB88320;
            else crc >>= 1;
        }
    }
    return crc ^ 0xFFFFFFFF;
}
int main() {
    Register<uint32_t> r = Register<uint32_t>{ .value = 0xde'ad'be'ef };
    uint32_t val = getValue(r) catch (e) {
        `inline("hlt", "");
        return 1;
    };
    uint32_t crc = crc32(&val, sizeof val);
    printf("CRC32: 0x%08x\n", crc);
    return 0;
}
```

> On a hosted OS with virtual memory, dereferencing 0xB8000 (the physical VGA text buffer) will segfault.

Book is [here](https://youg-otricked.github.io/QCBook/).

**More Powerful Than Explosives™**/j

## What is QuarticC?

C⁴ is a compiled, statically typed C-style systems programming language, focused on no global scope pollution and keeping code clean while still giving you minute control.
Whether your codebase is 100 or 100,000 lines long, code should still make sense next week, even to the person who wrote it.

---

# Quick Start

Use the [Package & Version Manager](https://github.com/Youg-Otricked/quartic-c-manager), or:

### Installation

#### Install Script:

Run:

```bash
curl -fsSL https://raw.githubusercontent.com/Youg-Otricked/QuarticC/master/scripts/install.sh | sh
```

It installs everything for you.

# Sections

- [Roadmap](#feature-roadmap)
- [Manual Memory Management](#manual-memory-management)
- [Include System](#include-system)
- [Why QuarticC?](#why-quarticc)
- [Code Conventions](#conventions)
- [Type collections, Collection types](#type-collections-and-collection-types)
- [Systems-y stuff](#c-interop-and-inline-asm)
- [Generics and Iterators](#generics)
- [Misc.](#performance-comparison)

---

# Versioning Scheme

QuarticC uses the following versioning scheme:
`cMa.Mo.MiP`
, where `c` is critical, for massive additions, such as the compiler being added, `Ma` being major versions, tracking large collections of features, `Mo` being moderate versions, tracking collections of similar features, `Mi` being minor versions, which track individual feature milestones within the current moderate version's theme, and `P` being the patch version.
For the version
`x1.2.3p4`
`c` = `x`
`Ma` = `1`
`Mo` = `2`
`Mi` = `3`
`P` = `4`

P is omitted if it is 0.
Critical versions represent the largest generational milestones in QuarticC's development.

v = Interpreter
x = Compiler (Current)
f = Feature-complete (equivelent to 1.0 in semver)
s = Self-hosted compiler

Critical versions are intentionally rare and denote architectural milestones,
not language features.

Development toward future critical versions may begin before the current
critical version is complete. Multiple critical generations may therefore
be in development simultaneously.

Modern versioning places a p before patch and allows Mi to grow beyond 9. Versions below x1.5.4 have digit one past the second . be Mi and the rest be patch.
Unlike semantic versioning, QuarticC versions describe the scale and category of language evolution rather than API compatibility.

# Development Status

Current Version: x1.5.4 = "Deprecations, Formatter, More STL, Debug Symbols,Other QOL"

# Current Version Highlights

```text
Critical
└─ Added Compiler

Major
└─ 1.0

Moderate
└─ Deprecations

Minor
└─ Returning Stmts

Patch
└─ N/A
```

# Recent Deprecations / Breaking Changes

These are deprecations in the past 3 moderate versions (`x1.3.* -> x1.5.*`)

Old way of using Unions.
Try Catch.
Random Intrisics
Strings.
A lot of intrinsics.
Standard IO.

# Upcoming Deprecations:

Large amounts of intrinsic functions. Assume no intrinsics that are c-backed other than conversions files and heap will be available.

## Feature Roadmap

| Category            | Feature                                                       | Status  |
| ------------------- | ------------------------------------------------------------- | ------- |
| **Core Logic**      | Variables & Types (`int`, `float`, `double`, `char`, `bool`)  | Done    |
|                     | Constants (`const`) & `auto` Inference                        | Done    |
|                     | Long and Short types                                          | Done    |
| **Operators**       | Standard Math & Expressions (includes `#^` power operator)    | Done    |
|                     | Control Flow (`if/else`, `switch`, `while`, `for`, `foreach`) | Done    |
| **Functions**       | Functions with Default Parameters                             | Done    |
|                     | Lambdas & Higher-Order Functions                              | Done    |
|                     | **Native Multi-Return Values**                                | Done    |
| **Data Structures** | Arrays                                                        | Done    |
|                     | Enums                                                         | Done    |
| **Advanced**        | Structs, Classes, & Namespaces                                | Done    |
|                     | Union Types (TypeScript-style)                                | Done    |
|                     | Advanced OOP & Operator Overloading                           | Done    |
|                     | Manual Memory Management                                      | Done    |
|                     | Stdlib Part 1 & 2                                             | Done    |
|                     | Stdlib Part 3                                                 | Done    |
|                     | Stdlib Part 4                                                 | Planned |
|                     | Inline ASM                                                    | Done    |
|                     | Generics                                                      | Done    |
|                     | Classes                                                       | Done    |
|                     | Structs                                                       | Done    |
|                     | Unions                                                        | Done    |
|                     | Functions & Methods                                           | Done    |
|                     | Variadic Generic Arguments                                    | Planned |
|                     | `restrict`, `out`, `inout`, `volatile`                        | Done    |
|                     | Extern                                                        | Done    |
|                     | Bitwise Logic                                                 | Done    |
|                     | Really fancy operator overloads                               | Done    |
|                     | Try/Catch                                                     | Done    |
|                     | Error message quality and helpfulness upgrade                 | Done    |

See the full list of remaining features in the [roadmap](https://github.com/Youg-Otricked/QuarticC/blob/master/notes/roadmap.md).

# Contributing

If you want to contribute to C^4, fork the repository, make your changes, and open a pull request.

## Commit Syntax

Commits should follow this format:

```text
category(thing): message
```

Available categories:

```text
improve       Improvements to existing functionality
feat          New functionality or language features
clean         Code cleanup, refactoring, or technical debt
errors        Changes to diagnostics, warnings, or error handling / adding more errors, warnings, notes, help, suggestions, etc
fix           Bug fixes
todo          Something to do before this PR is merged. (Must be part of another commit)
finish        Finished a todo.
feat::partial Partiallly finished, similar to todo, but active work/50% done. Finish should also be used on this.
remove        Delete a feature. More narrow clean
rev           Revision on previous commit/todo/partial, not done yet
oops          Forgot to add to previous commit
change        An actual change, not a improvment or a new feature. e.g. changing a syntax. Can have an additional too, such as change(x, y)
feat::minor   Minor feature / QOL improvment, not neccesarily a full featutre
```

For example:

```text
feat(parser, compiler): add modifier support
errors(warnings, diagnostics, help, suggestions): add help suggestions to warnings
clean(compiler): simplify type checking
fix(codegen): handle missing returns in main
improve(lexer): reduce tokenization overhead
feat::partial(install): mostly finished install script
```

If your commit is about multiple catagorys, comma-seperate.

```text
errors(warnings),feat(cli-flags): added warnings & -W flags
```

Finish syntax is:

```text
finish(catagory(commit)::named)
```

if the catagory is todo, parens can be ommited, commit can be ommited. For example:

```text
finish(feat::partial(HEAD~1)::install)
```

if your commit thing is a stdlib improvment, prefix it with `std::`

```text
feat(std::Vector):...
```

if your commit is a breaking change, put a ! between the topic and the ( for each breaking change, such as

```text
clean!(string),change!(unions): ...
```

But at least make your commits sensical. Unlike mine

```commit
FINALLY IM DONE WHY DID THAT TAKE 5 DAYS AAGHAGAHGAH IT WORKS
```

Please don't.

## Most Usefull/Needed Contributions

The following are a list of great high-importance/starter contributions.

- Incremental Builds (cache.h already contains the hashing, it just needs to be hooked up and made work) (high-importance)
- Make References More Surefire (test + fix) (starter + high-importance))
- File-To-Header (starter + high-importance)
- Error Improvements (starter + high-importance)

---

## License

MIT License - See [LICENSE](./LICENSE.txt) for details

---

## Manual Memory Management

```cpp
namespace Exported {
    #include <IO, std/io.hqc>
}
int main() {
    int* ptr = `malloc(sizeof "int");
    *ptr = 42;
    IO::qout("%p", ptr);
    `free(ptr);
}
```

## Include system

```cpp
namespace Exported {
/*
Exported namespaces are merged during include resolution.
See the include-system docs for full details.
*/
    #include <Math, std/math/core.hqc> // std is an alias for ~/.qc/lib/std. This line imports the Math namespace from the standard library.
}

int main() {
    return Math::max<int>(1234, 432); // Using the math namespace.
}
```

Want to learn more? Check out the [docs for it](https://youg-otricked.github.io/QuarticC/include.html).

---

## Why QuarticC?

| **Feature**                 | **C++**              | **Zig**              | **Rust**       | **QuarticC**           | **C**                           |
| --------------------------- | -------------------- | -------------------- | -------------- | ---------------------- | ------------------------------- |
| **Comp + Run**              | Medium               | Fast                 | Medium-Slow    | Medium-Fast            | Fastest                         |
| **Compile Time (relative)** | Slow                 | Fast (Direct-to-ASM) | (Really) Slow  | Medium                 | Fastest                         |
| **Runtime**                 | Fast                 | Fast                 | Fast           | Fast                   | Fast                            |
| **Memory safety**           | Manual               | GPA                  | Borrow checker | Manual                 | Manual                          |
| **Multi-return**            | Structs              | Tuples               | Tuples         | **Native** (Or tuples) | Structs                         |
| **Generics**                | Templates + Concepts | Type as Argument     | Trait Based    | Constraint-Based       | No (Macro Hell does not count.) |
| **Memory Control**          | Yes                  | Yes                  | Ehhh           | Yes                    | Yes                             |

Based on the last reliable benchmark results, QuarticC showed performance in the same general range as C++, while offering a similar set of quality-of-life improvements found in languages such as Zig.According to most recent benchmarks, in tested cases C^4 runs either at a similar or faster speed than C++, with equal or faster compiles.

---

## Conventions

QuarticC has unusual naming conventions:

| **Type**                               | **Convention**         | **Why?**                                                                                                                      |
| -------------------------------------- | ---------------------- | ----------------------------------------------------------------------------------------------------------------------------- |
| **Variables**                          | `snake_case`           | It's familiar to Python devs who changed their ways, C++, C, Zig, Go, and Rust devs.                                          |
| **Functions**                          | `camelCase`            | It allows for instant knowledge between if an identifier is a var, or function (lambdas use var casing, not function casing)  |
| **User Types**                         | `PascalCase`           | It is common across basically every programming language.                                                                     |
| **Constants**                          | `SCREAMING_SNAKE_CASE` | Same as above.                                                                                                                |
| **Private Member Variables**           | `__snake_case`         | Variable case prepended with __. Most underscores.                                                                            |
| **Protected Member Variables**         | `_snake_case`          | Less underscores.                                                                                                             |
| **Protected Methods**                  | `__camelCase`          | Unique casing, more underscores.                                                                                              |
| **Private Methods**                    | `camel_Snake_Case`     | Function casing, more underscores.                                                                                            |
| **Namespaces**                         | `PascalCase`           | Same as user types.                                                                                                           |
| **Namespaces Not Meant For Inclusion** | `Pascal_Snake_Case`    | Unique casing style, more underscores, you have to be trying to include this.                                                 |
| **Global Scope Functions**             | `camel_Snake_Case`     | Unique casing style, more underscores, similarity to private methods is intentional, because global scope cannot be included. |
| **Methods Used By Compiler**           | `_camelCase`           | Different from everything else. (these methods are iterators and stuff. Methods you define and compiler uses)                 |
| **Compiler Reserved**                  | `_qc_, __qc_ and qc_`  | Unique, hard to use accidently                                                                                                |
| **Compiler Intrinsics**                | \` + `snake_case`      | Unique, impossible to use accidently                                                                                          |

Max line size is around 120 _relative to your starting indentation_, tabs or spaces, lf newlines, comments are `//`, doc comments are `///`, top-level doc comments are `//!`, eof faq/impl comments are `//?`. File paths are unquoted, everything other than main should go in a namespace when applicable, and namespaces should fit the following rules:

1. Namespaces should do one thing well, similar to the UNIX philosophy,
2. Namespaces should have either:

        1. one type or group of tightly related types such as bigints and their core helpers,
        2. above + namespaces containing extra helpers
        3. helper functions / utility functions (think a `Math` namespace with log, cos...)
        4. OR anything if directly mapping  C/C++/Zig/Rust code to C^4

3. Types in namespaces should have short names: The namespace should have the longer name
   e.g.

```qc
namespace Array {
    class Arr<T, int S = 0> {
        ...
    }
}
```

Pointer asterisks bind to the type rather than the variable. The final * belongs to the declarator, unless it's a function return type. Then it's all on the type.

```
int** *x;
int* ptr_add(int *p) ...
```

Files are `kebab-case`. This is optional.
QuarticC naming conventions are designed to make code readable without requiring the reader to inspect library code. Names should provide immediate context.
My rule: `RTFM` once, not `RTMSCE5S` (Read The Manual and Source Code Every 5 Seconds), and these conventions make things hard to forget or mis-type, unlike C/C++ where every library uses entirely different conventions.

Example:

```
namespace Network {
    class Client {
        char *server_name;

        void connectToServer() {
            ...
        }
    }
}
namespace Not_Embezzeling { // Intentionally formatted as a non-inclusion namespace.
    // Sure, you may not want to type all of that. That means your users absolutely don't.
    ..
}
```

## Ideals

QuarticC follows four core rules:

- Forced Cleanliness: QuarticC is designed to reward readable code. Language features should make the obvious solution the clean solution. Clean is not defined as 'Convenient for language', it means what it should be. Clean is not a "pythonic" equivalent; it is self-explanatory.
- Your Memory, Your Problem: QuarticC does not prevent dangerous code. It expects the programmer to understand the consequences. If you want, you can write a segfault handler with a segfault in it. QuarticC is strongly typed, but union types are designed to be ergonomic rather than restrictive. Unlike Rust or TypeScript, QuarticC does not force exhaustive narrowing before every union operation. I will give you a loaded shotgun. If you blow your leg off, don't blame the gunsmith.
- No Hiding: QuarticC is an explicit language, so your code does what it looks like it does. Nothing is hidden inside the parser while pretending to be stdlib, nothing is hidden away in some back catacomb. If it is an intrinsic, it says it is.
- No Excessive Syntax: No capture lists on lambdas, no templates, no infinite <>, no Rust "bird droppings", no ! and @ everywhere.

## Compiler Architecture

QuarticC uses a classic multi-pass compilation pipeline:

1. **Lexical Analysis / Preprocessing:** Custom lexer converts text to tokens in one loop.
2. **AST Parsing:** Recursive descent parser generating a strongly typed Abstract Syntax Tree.
3. **Type Checking & Semantic Analysis:** Resolves user-defined types, namespaces, and TypeScript-style union types. The unique thing is that this pass is _merged with the compilation/codegen phase_
4. **Intermediate Representation (IR):** Generates LLVM IR. Target-aware pointer arithmetic is achieved dynamically via target-specific DataLayout queries.
5. **Codegen:** Emits native platform object files (`.o`) or WebAssembly binaries via LLVM's target machines.

---

## Multi Return

```cpp
namespace Exported {
    #include <IO, std/io.hqc>
}
int, char *GetStatus() {
    return 200, "Success";
}
int main() {
    int code, char *alias = GetStatus();
    IO::qout("Code: %i, AKA: %s\n", code, alias);
    return 0;
}
```

## Type collections and collection types.

Union types and aliases use the exact same syntax.

```cpp
int main() {
    // Union type.
    type IdT = int | char *
    IdT id = 101;
    id = "A101"; // Valid

    // Alias
    type UserID = int;
    UserID myId = 5;
}
```

Use of unions values requires conversion.

```cpp
    char *idVal = id as char *
```

Or you can match and the compiler will take the right branch for you.

```cpp
    match (id) {
        int(i) => IO::qout("Integer id: %i", i);;
        default => ...
    }
```

### Tagged Enums

Enums can have tags.

```qc
enum MyEnum {
    OK(int);
    NONE;
}
```

You construct enums like this:

```qc
MyEnum.OK(123);
MyEnum.NONE;
```

Normally, you can only access the descriminant of a enum. To access the tag, you must use a `match` (yes, C⁴ has both `switch` and `match`)

```qc
match (value) {
    MyEnum.OK(x) => ...
    ...
}
```

(You can also match on integers)

### Tuples

Tuples use the Zig-style syntax.

```qc
(int, int) makeCoordinate(int x, int y) {
    return (x, y);
}
```

This means you can use both tuples and raw values for multireturn, or make functions to unpack tuples.

```qc
int, int unpackCoordinate((int, int) coord) {
    return coord.0, coord.1;
}
```

---

## C interop and inline ASM

Extern "C" is the only supported extern style, and thus no string is needed to say where you are externing to.

```cpp
extern:
int add(int a, int b) {
    return a + b;
}
:extern
```

Extern is only for _externalizing_ api. To use _foreign_ code, you must put it in a `foreign` block.

```cpp
foreign:
int do_some_c_stuff(int x);
:foreign
```

---

The QuarticC inline ASM syntax is like a simplified version of the GCC syntax:

```cpp
inline(R"(
mov rax, 1
mov rdi, 1
mov rsi, $0r ; argument 1 (Hello, World!)
mov rdx, $1r ; argument 2 (14)
syscall
)"/* your inline asm string */, "Hello, World", 14, "~{rax,rdi,rsi,rdx}" /* clobbers */);
```

You can also use AT&T ASM syntax by making sure the first 5 characters of your ASM string are

```asm
; ATT
```

## Storage & Argument Specifiers

QuarticC has 4 special (non-`const`) storage modifiers.

1. `volatile`
   Volatile means the compiler won't optimize it. It can be used before variable declarations, or on function definitions. On methods, it must go after the access modifier and `final`, and before the return type.

```
volatile void infinite_time() {
    while(true) {
    }
    return;
}
```

2. `restrict`

`restrict` tells the compiler that this pointer is the exclusive access path to the referenced memory. Other unrelated pointers must not access the same memory in a way that violates the restrict contract. This allows more aggressive optimization.

Example:

```qc
void doSomePointer(int *restrict ptr, int *other) {
    *ptr = 10;
    *other = 20; // Undefined behavior if other points to the same memory as ptr
}
```

3. `out`
   Out tells the compiler that this parameter is write-only, and this memory address will not be copied. It also only exists for optimization purposes.

```qc
void writeOnly(out int p) {
    p = 123; // OK
    int x = p; // ILLEGAL. Breaks contract.
    int *x = &p; // ILLEGAL also.
}
```

4. `inout`
   Inout tells the compiler that this parameter will be read and written from, but its address will not be copied.

```qc
void rw(inout int p) {
    p = 123; // OK
    int x = p; // OK
    int *x = &p; // NOT OK
}
```

## Variadic arguments

QuarticC variadic arguments look like this:

```cpp
int add_all(...args) {
    int res = 0;
    while (!`is_empty(args)) {
        res += `next(args, "int");
    }
    return res;
}
```

`args` is a variadic argument (hence the `...`), which can be passed any number of parameters.
`is_empty` is a runtime compiler intrinsic that takes a variadic arg-list and returns whether it is empty.
`next` is a runtime compiler intrinsic that takes a variadic arg-list and the expected type and returns the next element in the arg list cast to that type.

You may use C-Style variadic arguments too, but _only in foreign blocks_.

```cpp
foreign:
void printf(char* fmt, ...);
:foreign
```

## Bitwise logic

QuarticC has all the standard bitwise logic operators; however, it has a non-standard XOR and Right-Shift token.
The Bitwise XOR operator in C^4 is `$`. It is `$` because ^ and ^^ are already used tokens, and C^4 avoids repeating tokens to improve quick readability.
The same logic applies for right-shift: `|>` is the right-shift token, because it allows the parser to immediately determine:

```
Node<Vector<X>> // Is this RSHIFT or ending generics?
```

This is easy to determine (because it would be illegal for rshift to be there); however, using this non-normal rshift operator allows it to be instant because:

```
Node<Vector<X>> // This is unrelated to RSHIFT
```

QuarticC also has a special operator for _logical_ right shift: :>. This is because it allows avoiding constantly casting between signed and unsigned integer types, unlike C++'s "arithmetic if signed, logical if unsigned"

2 more unique bitwise things QuarticC does:

1. Built-in rotations: `<<<` and `|>>` and `LROT` and `RROT`, allowing 1 instruction rotations instead of 6+.
2. - and - have lower priority than shifts. `3 << 3 + 2 == 26`. This is because the shift expression `l << r` is equivalent to `l * 2 ^ r`. If r was 2 + 2, that would be `l * 2 ^ 2 + 2`, which would be l * 4 + 2.

## Generics

QuarticC generics have simple syntax:

```
class C<T> {
    T x;
    C() {
    }
}
int main() {
    C<int> thing = C();
}
```

Generics are allowed on `struct`s, `class`es, `concept`s, unions, `enum`s, aliases, functions, and methods.
The unique thing about QuarticC's generics is its constraint system:
The constraint system follows this syntax:

```
<T([constraint]:[[!]<[typename]'|'...>]>
```

Main constraints are as follows:

```
usertype: non-primitive type
primitive: primitive type
pointer: any pointer type
numeric: any numeric type
```

So

```
<T(numeric:)>
```

Can be any primitive numeric type.
The subconstraint system is like this:

```
<T(:!int|char *>
```

This means "T can be any type other than int or char *.
The ! means not anything in this set, and the type|type means these types.
QuarticC also has non-type generic parameters.

```
<int S> // S is a non-type generic parameter (a compile time int)
```

In Rust,

```
<T(numeric:)>
// or if you had a concept for it
<T(proves Number:)>
```

Would be

```
<T: std::ops::Add<Output = T> + std::ops::Sub<Output = T> + std::ops::Mul<Output = T> + std::ops::Div<Output = T> + PartialOrd + Copy>
```

And in C++, it would be

```
template <typename T>
requires std::is_arithmetic_v<T>
T
```

or in old SFINAE C++

```
template <typename T, typename = std::enable_if_t<std::is_arithmetic_v<T>>>
T
```

And in Zig:

```
...(comptime T: type, ...) ... {
    switch (@typeInfo(T)) {
        .Int, .Float => ...,
        else => @compileError("T must be numeric"),
    }
}
```

## Iterators

Iterators work as follows:
The class you want to iterate must define the following method:

```qc
MyIterator _begin() // Returns an iterator to the beginning of the class

```

`_end` is optional, and returns an iterator to the end of the class.
The iterator itself MUST define the following 2 methods:

```qc
bool _atEnd() // Returns true if there is nothing left to iterate
T _next() // Returns the current value then moves to the next
```

and may define the following recommended extra methods:

```qc
bool _atStart() // Returns true if the iterator is currently at index 0
T _prev() // Returns the element at current index -- and decrements current index
void _moveTo(whateveryouwant idx) // sets index to idx
MyIterator<U> _map<U>(fn(T elem) -> U) // preforms a operation on every element
MyClass<T> _collect() // returns the class that this iterator iterates
MyIterator<T> _filter(fn(T elem) -> bool) // returns a iterator of only the elements that are true for that lambda
void _inval_destroy() // invalidates the collection this iterator iterates
MyIterator<T> _take(int n) // returns a iterator to the first n elements
MyIterator<T> _drop(int n) // returns a iterator skipping the first n elements
```

Example:

```qc
class ArrayIterator<T> {
    T* data;
    int size;
    int current_index;
    ArrayIterator(T* data, int size, bool is_end) {
        this->data = data;
        this->size = size;
        this->current_index = `ternary(is_end, size, 0);
    }
    bool _atEnd() {
        return this->size <= this->current_index;
    }
    T _next() {
        if (!this->_atEnd()) {
            return this->data[this->current_index++];
        }
        return this->data[this->current_index];
    }
    bool _atStart() {
        return this->current_index <= 0;
    }
    T _prev() {
        if (!this->_atStart()) {
            return this->data[--this->current_index];
        }
        return this->data[this->current_index];
    }
    void _moveTo(int index) {
        if (index >= this->size) {
            index = this->size - 1;
        } else if (index < 0) {
            index = 0;
        }
        this->current_index = index;
    }
}
class Array<T, int S = 0> {
    T* data;
    int size;
    Array() {
        this->data = nullptr;
        this->size = 0;
    }
    void operator[]=(T* data, int length) {
        if (length > S) {
            this->size = length;
        } else {
            this->size = S;
        }
        this->data = `malloc(sizeof "T" * this->size);
        for (int i = 0; i < this->size; i++) {
            this->data[i] = data[i];
        }
    }
    T operator[](int index) {
        return this->data[index];
    }
    ArrayIterator<T> _begin() {
        return ArrayIterator<T>(this->data, this->size, false);
    }
    ArrayIterator<T> _end() {
        return ArrayIterator<T>(this->data, this->size, true);
    }
}
```

The standard library collections have iterators in the structure of this:

```qc
namespace Array
    namespace Iterator {
        class It {
            ...
        }
    }
    class Arr {
        Iterator::It _begin() {
            ...
        }
        ...
    }
}
```

## Try/Catch and Error Returns

C^4 uses error-as-value error handling.

Errors are either:
Unions (first variant = happy path)
Enums (first variant = happy path)
Structs (integer at first field, ==0 is happy path)
Comming soon (hint: `_isOk`)

```qc
struct myerror {
    ...
}
type MyResult = int | myerror;
MyResult myThing() {
    return myerror{...};
}
```

Try falls errors through if the value is not a happy path, and unwraps non-error unions:

```qc
type MyError1 = int | Err;
type MyError2 = double | Err; // Unwrap
type MyError3 = char *| MyError1; // No Unwrap
MyError2 err2() {
    try err1(); // returns Err if fails, otherwise produces the int.
    ...
}
MyError3 err3() {
    try err1(); // returns MyError1 if fails, otherwise produces the int.
    ...
}
```

Catch handles error values.

```qc
int main() {
    double d = err2() catch {
        0.0;
    };
}
```

Braces may be ommitted if it is only one stmt long, and it must either terminate(return, panic, continue, unreachable, etc) or produce a value. The final stmt is the value produced.
You can capture the error by after catch wrapping it in parens, e.g: `catch (e) {...}`

## Defer

C^4 has `defer`, like Go and Zig.

## Concepts

C^4's concepts are like a combination of Typescript interfaces, Rust traits, and C++ concepts.

```qc
namespace Exported {
    #include <IO, std/io.hqc>
}
concept Printable {
    1_of {
        void print();
        void print(Self self);
    }
    default {
class:
        void print() {
            IO::qout("Printing. . .");
        }
else:
        void print(Self self) {
            IO::qout("Printing. . .");
        }
    }
}
class PDF {
    char *data;
    PDF(char *data) {
        this->data = data;
    }
    void print() {
        IO::qout("%s", this->data);
    }
}
class ASCII {
    char *data;
    ASCII(char *data) {
        this->data = data;
    }
}
struct Paper {
    char *data;
}
type File = PDF | ASCII;
/// Print would print PDFs data
PDF proves Printable;
/// Print would print "Printing. . ."
ASCII proves Printable;
/// Print would print the paper's data
Paper proves Printable with_proof { // with_proof block to add additional definitions, like impl in Rust
    void print(Self self) {
        IO::qout("%s", self.data);
    }
}
/// Would print "Printing. . ."
File proves Printable;
```

The `Self` arguments are explicit for non-class methods added through concepts. This is to emphasize _structs are not classes, and should stick to being POD_. Concepts only allow methods on structs because it's better for DRY than having 50 functions with similar names.

# Patterns

Patterns allow you to extend pattern matching with custom behavior for your types, such as:

```qc
pattern Process {
    Idle;
    Running(int time);
    Stopped(int code);
}
class Proc {
    string command;
    int run_time;
    int exit_code;
    ...
}
Proc fits Process(p) {
    Idle if (p->run_time == 0 && p->exit_code == -1);
    Running(p->run_time) if (p->exit_code == -1);
    Stopped(p->exit_code) if (p->exit_code >= 0);
}
```

Now match on Proc checks that fits statement to determine the branch.

## Statement Expressions

Match, For, While, Do-While, Loop, and Foreach statements can be used as expressions. Here's some examples:

```qc
int x = match (my_union) returning int {
    int (i) => 123;
    default => -1;
};
```

```qc
int z = while (true) returning int {
    break 123; // produces 123
}((fn () -> int { unreachable; })()); // default expression
```

```qc
int y = for ((int, int) {sum, i} = (0, 1); i < 11; i++) returning int {
    sum += i;
}(i); // default expression for if no value break is hit. Must be provided. (Does not exist on match as it is exhaustive)
```

Example one would be equivelent to `int x = 123` or `int x = -1` depending on my_union, two would be equivelent to `int z = 123`, and example three would be `int y = 55`.

## Simple File Example

```qc
namespace Exported {
    #include<Vector, std/collections/vector.hqc>
    #include <IO, std/io.hqc>
}
int main() {
    Vector::Vec<int> my_vec = [1, 2, 3];
    my_vec.push(123);
    IO::qout("%i", my_vec[2]);
    return 0;
}
```

---

# Benchmarks

All benchmarks were executed on Linux (`x86_64`) using `/usr/bin/time` across **500 runs per optimization tier** (4,000 total benchmark runs). Workload: identical compute-heavy arithmetic and bitwise algorithm global state.
Src can be found in the bench<...> files in the project root.

---

## 1. Executive Summary

| Category                        | Winner     | Advantage                                              |
| :------------------------------ | :--------- | :----------------------------------------------------- |
| Compilation Speed               | C^4 (`qc`) | ~1.85x faster (up to 47.3% lower latency)              |
| Compiler Memory (Peak RSS)      | C^4 (`qc`) | 31.6% less RAM (~60 MB leaner)                         |
| Compiler OS Page Faults         | C^4 (`qc`) | 68.4% fewer page faults (~10,000 fewer faults/compile) |
| Unoptimized Runtime (`-O0`)     | C^4 (`qc`) | 2.0x faster (50.0% reduction in execution time)        |
| Optimized Runtime (`-O1`–`-O3`) | Tie        | Exact Parity (Both clock identical 30.00 ms)           |
| Binary Runtime Memory           | C^4 (`qc`) | 44.7% less memory (2.11 MB vs 3.81 MB)                 |

## 2. Compilation Performance (500 Runs Averaged)

### Speed & CPU Overhead

| Opt Level | Compiler   | Elapsed Time | User CPU Time | Sys CPU Time | CPU Util | Relative Speed        |
| :-------- | :--------- | :----------- | :------------ | :----------- | :------- | :-------------------- |
| `-O0`     | Clang C++  | 301.54 ms    | 271.60 ms     | 23.82 ms     | 99.0%    | 1.00x                 |
|           | C^4 (`qc`) | 159.02 ms    | 95.40 ms      | 8.50 ms      | 68.7%    | 1.90x faster (-47.3%) |
| `-O1`     | Clang C++  | 313.14 ms    | 282.86 ms     | 23.64 ms     | 99.0%    | 1.00x                 |
|           | C^4 (`qc`) | 168.74 ms    | 48.28 ms      | 11.22 ms     | 39.0%    | 1.86x faster (-46.1%) |
| `-O2`     | Clang C++  | 314.12 ms    | 283.80 ms     | 24.12 ms     | 99.0%    | 1.00x                 |
|           | C^4 (`qc`) | 169.04 ms    | 49.26 ms      | 11.40 ms     | 39.5%    | 1.86x faster (-46.2%) |
| `-O3`     | Clang C++  | 315.72 ms    | 284.98 ms     | 23.88 ms     | 99.0%    | 1.00x                 |
|           | C^4 (`qc`) | 171.54 ms    | 55.04 ms      | 11.78 ms     | 42.6%    | 1.84x faster (-45.7%) |

> _Note: At `-O3`, C^4 uses 5.2x less User CPU time (55.04 ms vs 284.98 ms) by eliminating C++ preprocessor and template instantiation overhead._

### Memory & System Overhead

| Opt Level | Compiler   | Peak RSS (MB)          | Minor Page Faults | Major Faults | I/O (Out) |
| :-------- | :--------- | :--------------------- | :---------------- | :----------- | :-------- |
| `-O0`     | Clang C++  | 177.84 MB (182,110 KB) | 14,777.7          | 0            | 40.0      |
|           | C^4 (`qc`) | 129.70 MB (132,818 KB) | 5,080.1           | 0            | 416.0     |
|           | _Delta_    | _-27.1% RAM_           | _-65.6% faults_   | —            | —         |
| `-O1`     | Clang C++  | 177.97 MB (182,239 KB) | 14,802.2          | 0            | 40.0      |
|           | C^4 (`qc`) | 128.79 MB (131,886 KB) | 4,625.0           | 0            | 72.0      |
|           | _Delta_    | _-27.6% RAM_           | _-68.8% faults_   | —            | —         |
| `-O2`     | Clang C++  | 177.97 MB (182,244 KB) | 14,835.1          | 0            | 40.0      |
|           | C^4 (`qc`) | 128.75 MB (131,841 KB) | 4,627.8           | 0            | 72.0      |
|           | _Delta_    | _-27.6% RAM_           | _-68.8% faults_   | —            | —         |
| `-O3`     | Clang C++  | 188.09 MB (192,601 KB) | 14,635.2          | 0            | 40.0      |
|           | C^4 (`qc`) | 128.73 MB (131,819 KB) | 4,620.6           | 0            | 72.0      |
|           | _Delta_    | -31.6% RAM (-59.4 MB)  | -68.4% faults     | —            | —         |

---

## 3. Binary Runtime & Efficiency (500 Runs Averaged)

### Execution Time

| Opt Level | Clang (C++) Binary | C^4 Binary | Speedup / Delta              |
| :-------- | :----------------- | :--------- | :--------------------------- |
| `-O0`     | 60.00 ms           | 30.00 ms   | 2.00x faster (+100% speedup) |
| `-O1`     | 30.00 ms           | 30.00 ms   | Parity (1.00x)               |
| `-O2`     | 30.00 ms           | 30.00 ms   | Parity (1.00x)               |
| `-O3`     | 30.00 ms           | 30.00 ms   | Parity (1.00x)               |

### Runtime Memory & Footprint

| Opt Level | Binary     | Peak RSS (KB)   | Peak RSS (MB) | Minor Faults    |
| :-------- | :--------- | :-------------- | :------------ | :-------------- |
| `-O0`     | Clang C++  | 3,891.34 KB     | 3.80 MB       | 150.9           |
|           | C^4 (`qc`) | 2,334.83 KB     | 2.28 MB       | 97.9            |
|           | _Delta_    | _-39.9% memory_ | —             | _-35.1% faults_ |
| `-O1`     | Clang C++  | 3,892.55 KB     | 3.80 MB       | 150.7           |
|           | C^4 (`qc`) | 2,156.53 KB     | 2.11 MB       | 90.6            |
|           | _Delta_    | _-44.6% memory_ | —             | _-39.9% faults_ |
| `-O2`     | Clang C++  | 3,898.58 KB     | 3.81 MB       | 150.8           |
|           | C^4 (`qc`) |                 |               |                 |

## Known Limitations

Volatile does not exist on structs or class fields, and does not work on property accesses. In general, volatile is not 100%.

Made by [Luca Fazio](https://github.com/Youg-Otricked)
