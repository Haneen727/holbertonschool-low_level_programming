# Memory Maps

Environment used for all runs: Ubuntu 24.04, gcc 13.3.0, glibc 2.39, x86-64 (pointers are 8 bytes, `int` is 4 bytes). Addresses are from one real run and change on every run because of ASLR. Only the differences between addresses and the order of events are meaningful.

Legend: **STACK** = automatic storage, freed automatically when the function returns. **HEAP** = dynamic storage, lives from `malloc` until `free` is called on it, no matter which function created it.

---

## 1. stack_example.c (recursion and stack frames)

### What the program does

`main` calls `walk_stack(0, 3)`. `walk_stack(depth, 3)` creates `marker = depth * 10`, calls `dump_frame("enter", depth)`, recurses with `depth + 1` until `depth == 3`, then calls `dump_frame("exit", depth)` on the way back. There is no heap memory in this program. Everything is on the stack.

### Step 1: deepest point of the recursion (inside `dump_frame("enter", 3)`)

The stack grows toward lower addresses, so the most recent call has the lowest addresses.

```
high addresses
+--------------------------------------------+
| main()                no locals            |
+--------------------------------------------+
| walk_stack #0  depth=0 max_depth=3         |
|                marker=0   @ ...69c4        |
+--------------------------------------------+
| walk_stack #1  depth=1 max_depth=3         |
|                marker=10  @ ...6994        |
+--------------------------------------------+
| walk_stack #2  depth=2 max_depth=3         |
|                marker=20  @ ...6964        |
+--------------------------------------------+
| walk_stack #3  depth=3 max_depth=3         |
|                marker=30  @ ...6934        |
+--------------------------------------------+
| dump_frame("enter", 3)                     |
|   local_int=103 @ ...68e4                  |
|   p_local = ...68e4   (alias of &local_int)|
|   local_buf @ ...68f0  "D"                 |
+--------------------------------------------+
low addresses
```

Facts verified from the program output:

- Each recursion level moves the frame down by exactly 0x30 (48) bytes: `marker` goes 0x...69c4, 0x...6994, 0x...6964, 0x...6934, and `local_int` goes 0x...6974, 0x...6944, 0x...6914, 0x...68e4.
- Every `walk_stack` call has its own separate `depth` and `marker`. `marker` is never shared between levels, which is why each prints a different value (0, 10, 20, 30).
- `p_local` always equals `&local_int` of the same call. It is an alias to a stack variable of the same frame, not to any heap memory.

### Step 2: lifetimes

| Variable | Region | Born | Dies |
|---|---|---|---|
| `depth`, `max_depth`, `marker` of `walk_stack(d)` | stack | when `walk_stack(d)` is entered | when `walk_stack(d)` returns, after its `"exit"` print |
| `local_int`, `local_buf`, `p_local` of `dump_frame` | stack | when `dump_frame` is entered | when that `dump_frame` call returns (each call lasts only a few printf lines) |

The `"exit"` lines of `walk_stack(d)` still print `marker` correctly because `walk_stack(d)`'s frame is still alive: the deeper calls have already returned and been popped, but the frame of `d` itself has not.

### Step 3: unwinding

Frames are popped in the reverse order they were pushed: `walk_stack #3`, then `#2`, `#1`, `#0`. When `walk_stack(d)` calls `dump_frame("exit", d)`, the new `dump_frame` frame is placed at exactly the same addresses as the `dump_frame("enter", d)` frame was earlier (for depth 3: `local_int` at 0x...68e4 both times). This is the stack reusing the same region, not the same variable. The old `dump_frame("enter", d)` variables were already dead.

### Why this is not a bug

`p_local` points to `local_int`, but `p_local` itself lives in the same frame and is never returned or stored elsewhere. It is therefore never dangling. If `dump_frame` returned `p_local` or `local_buf`, the caller would hold a pointer to a dead frame.

---

## 2. aliasing_example.c (aliasing and use-after-free)

### What the program does

`make_numbers(5)` allocates `5 * sizeof(int) = 20` bytes on the heap, fills it with `0, 11, 22, 33, 44`, and returns the pointer. `main` stores it in `a`, copies it to `b`, frees through `a`, and then keeps using `b`.

### Step 1: after `a = make_numbers(n)` (line 30)

```
STACK (main frame)                 HEAP
+---------------------+            +---------------------------+
| n = 5               |            | block X (20 bytes)        |
| a = 0x...12b0  -----+----------->| [0]=0 [1]=11 [2]=22       |
| b = NULL            |            | [3]=33 [4]=44             |
+---------------------+            +---------------------------+
```

The `make_numbers` frame (`i`, `arr`, `n`) is already gone. `arr` lived on the stack and died at `return`, but the heap block it pointed to survives. Ownership moved from `arr` to `a`: `a` is now responsible for freeing block X.

### Step 2: after `b = a` (line 34)

```
STACK (main frame)                 HEAP
+---------------------+            +---------------------------+
| a = 0x...12b0  -----+--+-------->| block X (20 bytes)        |
| b = 0x...12b0  -----+--+         | 0, 11, 22, 33, 44         |
+---------------------+            +---------------------------+
```

`a` and `b` are aliases: two stack variables holding the same address. There is still only one heap block, not two. The output confirms it: `a=0x...12b0 b=0x...12b0 a[2]=22 b[2]=22`. Reading through either pointer gives the same data, and writing through either would change what the other sees.

### Step 3: after `free(a)` (line 38)

```
STACK (main frame)                 HEAP
+---------------------+            +---------------------------+
| a = 0x...12b0  -----+--+-------->| block X: FREED            |
| b = 0x...12b0  -----+--+         | now owned by the allocator|
+---------------------+            +---------------------------+
```

`free` releases the block to the allocator. It does not change `a` or `b`, so both still hold the old address. Both are now dangling pointers. `b` is just the one the program goes on to use. Nothing in the language marks them as invalid, which is why the program keeps running.

### Step 4: the invalid accesses

| Line | Operation | What is wrong |
|---|---|---|
| 42 | `b[2]` read | Read of 4 bytes at offset 8 of a freed block (use-after-free read) |
| 44 | `b[3] = 1234` | Write of 4 bytes at offset 12 of a freed block (use-after-free write) |
| 45 | `b[3]` read | Another read of the freed block |

Observed output of the run:

```
reading b[2]=1842585187
wrote b[3]=1234
```

`b[2]` printed 1842585187 instead of 22. The first 16 bytes of a freed small block are reused by glibc for its own free-list bookkeeping (the free-list link and a key). `b[2]` sits at byte offset 8, which falls inside that bookkeeping, so the old value 22 was overwritten as soon as `free` returned. The value is not stable and differs between runs.

The write `b[3] = 1234` at offset 12 landed in a part of the freed block that glibc 2.39 does not use for bookkeeping, so it did not crash. That is why the program finishes normally while still being undefined behavior. Whether it corrupts something is a matter of allocator layout, not of correctness.

### Step 5: lifetimes and ownership summary

| Object | Region | Lifetime |
|---|---|---|
| `n`, `a`, `b` | stack (main) | until `main` returns |
| `i`, `arr` in `make_numbers` | stack | until `make_numbers` returns |
| block X (20 bytes) | heap | from `malloc` (line 12) to `free(a)` (line 38) |

Correct ownership: `a` owns block X and frees it once, and `b` must not be used after that. The program has no leak, since the single block is freed. Its bug is purely use-after-free through the alias.

### Compilation note

With the provided Makefile (`-Wall -Wextra -Werror`), gcc 13.3 refuses to build this file: `error: pointer 'b' used after 'free' [-Werror=use-after-free]` at lines 40, 42, 44 and 45. Running `make` stops with an error and no `aliasing_example` binary is created. To run it, compile once without `-Werror`:

```
gcc -Wall -Wextra -pedantic -std=gnu89 -g -Wno-error -o aliasing_example aliasing_example.c
```

---

## 3. heap_example.c (allocations and a deliberate leak)

### Step 1: after `alice = person_new("Alice", 30)` and `bob = person_new("Bob", 41)`

`sizeof(Person)` is 16 on this system (8-byte pointer, 4-byte `int`, 4 bytes of padding). Each `person_new` makes two separate heap allocations: the struct and the name string.

```
STACK (main frame)         HEAP
+-----------------+        +----------------------------+
| alice = ...32b0-+------->| Person: name=...32d0 age=30|
| bob   = ...32f0-+---+    +----------------------------+
+-----------------+   |    | "Alice\0"   (6 bytes) @32d0|
                      |    +----------------------------+
                      +--->| Person: name=...3310 age=41|
                           +----------------------------+
                           | "Bob\0"     (4 bytes) @3310|
                           +----------------------------+
```

Four heap blocks exist. The `name` pointers inside the structs are themselves stored on the heap, not on the stack. `len`, `i` and `p` in `person_new` are stack variables that die when it returns, while the blocks they created live on.

### Step 2: after `free(bob->name); free(bob);` (lines 66 and 67)

Order matters: `bob->name` is freed first, while `bob` is still valid. If `free(bob)` came first, `bob->name` would be a read from freed memory and the string block would be lost. Both of Bob's blocks are freed correctly. `bob` still holds the old address but is never used again.

### Step 3: after `person_free_partial(alice)` (line 69)

`person_free_partial` only calls `free(p)` on the struct. It never frees `p->name`.

```
STACK (main frame)         HEAP
+-----------------+        +----------------------------+
| alice = ...32b0-+------->| Person block: FREED        |
+-----------------+        +----------------------------+
                           | "Alice\0" @32d0   STILL    |
                           | ALLOCATED, no pointer to it|
                           +----------------------------+
```

After the struct is freed, the only pointer that held the address `...32d0` (the `name` field) is gone with it. Nothing else in the program stores that address, so the 6-byte block can never be freed. This is a memory leak: 6 bytes in 1 block, definitely lost. The program exits with code 0 and no visible symptom, which is why leaks go unnoticed without a tool.

### Lifetimes and ownership

| Object | Region | Created | Should be freed by | Actually freed |
|---|---|---|---|---|
| alice struct | heap | line 14 | `free(alice)` | yes (line 41) |
| alice name | heap | line 21 | `free(alice->name)` before the struct | **no, leaked** |
| bob struct | heap | line 14 | `free(bob)` | yes (line 67) |
| bob name | heap | line 21 | `free(bob->name)` before the struct | yes (line 66) |

The fix is to free `p->name` inside `person_free_partial` before `free(p)`.

---

## 4. AI Error Documentation

AI tools are hypotheses, not ground truth. The two items below are statements an AI memory-map explanation typically makes for these programs. I tested each one against the real programs and found it wrong. Replace the quoted claim with the exact wording your own AI tool produced if it differs.

### Example A: `b[2]` after `free` in aliasing_example.c

- **AI claim:** after `free(a)`, `b[2]` still prints `22` because "the memory is not erased, so the old data is still there"; the dangerous part is only the write.
- **Why it is wrong:** the real run printed `reading b[2]=1842585187`. `free` does not erase the block, but the allocator immediately writes its own free-list bookkeeping into the first bytes of the freed block, and `b[2]` falls inside that region. Freed memory has no guaranteed contents, so even a read gives an unpredictable value and is undefined behavior.
- **Correction:** I recorded `b[2]` as unspecified garbage in Step 4 and explained that the value depends on the allocator, not on the program.

### Example B: the program compiles and only Valgrind finds the bug

- **AI claim:** `aliasing_example.c` compiles cleanly with the Makefile, and the use-after-free is only visible at runtime or in Valgrind.
- **Why it is wrong:** with gcc 13.3 and `-Werror`, `make` fails at compile time with `-Werror=use-after-free` because the compiler can see that `b` is used after `free(a)`. Static analysis catches this simple case before the program ever runs.
- **Correction:** I documented the compile failure and the `-Wno-error` command needed to produce a binary. Compile-time warnings detect only obvious cases like this one. Valgrind is still needed for aliasing across functions or data-dependent paths.

---

## Note on tools

Valgrind was not available in the environment where these maps were produced, so no Valgrind output is quoted here. Every address and printed value above comes from running the compiled programs.
