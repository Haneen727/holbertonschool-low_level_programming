# Valgrind Analysis

Tool: Valgrind 3.26.0 (Memcheck). Environment: Ubuntu under WSL2, x86-64, programs compiled with `-Wall -Wextra -pedantic -std=gnu89 -g -Wno-error`. `-Wno-error` was needed because `aliasing_example.c` is rejected by the Makefile's `-Werror` (gcc reports `use-after-free` at compile time).

Command used for each program:

```
valgrind --leak-check=full --show-leak-kinds=all --track-origins=yes ./program
```

Addresses and process IDs below come from one real run. Block offsets and sizes are the meaningful parts. Line numbers refer to the `.c` files in `programs/`.

## Summary

| Program | Errors reported | Classification | Root cause |
|---|---|---|---|
| stack_example | 0 | none | all memory is stack, every access happens while the frame is alive |
| heap_example | 1 | definite leak, 6 bytes in 1 block | lost ownership: `free(p)` without freeing `p->name` |
| aliasing_example | 3 | 2 invalid reads + 1 invalid write of size 4 | use-after-free through the alias `b` |
| crash_example | 1 (plus SIGSEGV) | invalid write at address 0x0 | NULL pointer dereference, return value never checked |

No "uninitialised value" warnings appeared in any program, so `--track-origins=yes` had nothing to report.

---

## 1. stack_example

```
HEAP SUMMARY:
    in use at exit: 0 bytes in 0 blocks
  total heap usage: 1 allocs, 1 frees, 4,096 bytes allocated
ERROR SUMMARY: 0 errors from 0 contexts
```

**Classification:** no error.

**Explanation:** the program has no `malloc` of its own. The single 4,096-byte allocation is the buffer that `printf` creates for `stdout` inside the C library, and it is freed at exit, so allocs equals frees. Memcheck does not track the validity of stack variables the way it tracks heap blocks, but nothing here would be wrong anyway. Each `local_int`, `local_buf` and `marker` is only used while its function frame is alive, and `p_local` points to a variable in the same frame. The addresses in the output confirm the frame layout from the memory maps: each recursion level is exactly 0x30 bytes lower (`marker`: 0x...ea4, 0x...e74, 0x...e44, 0x...e14), and the `[exit]` lines reuse the same addresses as the `[enter]` lines of the same depth.

---

## 2. heap_example

```
6 bytes in 1 blocks are definitely lost in loss record 1 of 1
   at malloc (vg_replace_malloc.c:447)
   by person_new (heap_example.c:21)
   by main (heap_example.c:51)

definitely lost: 6 bytes in 1 blocks
total heap usage: 5 allocs, 4 frees, 4,138 bytes allocated
```

**Classification:** memory leak, "definitely lost" (leak due to lost ownership).

**Memory object involved:** the name string `"Alice"` (5 characters plus the terminating NUL = 6 bytes), allocated at `heap_example.c:21` inside `person_new`, called from `main` at line 51 (`alice = person_new("Alice", 30)`).

**Why it happens:**
1. `person_new` makes two heap blocks per person: the `Person` struct (16 bytes) and the name string. The struct holds the only pointer to the string, in `p->name`.
2. `person_free_partial(alice)` (line 69) executes only `free(p)` (line 41). It frees the struct but never frees `p->name`.
3. Once the struct is freed, the stored address of the string is gone. No variable on the stack or the heap holds it anymore. The block is still allocated but unreachable, so no code can ever free it. That is what "definitely lost" means: Valgrind found no pointer to the block anywhere at exit.

**Why only Alice leaks:** `main` frees Bob correctly, with `free(bob->name)` (line 66) before `free(bob)` (line 67). The order matters: after `free(bob)`, `bob->name` could no longer be read safely.

**Reading the allocation counts:** 5 allocs and 4 frees. The program makes 4 allocations (2 structs, 2 names) and the C library makes 1 more (the 4,096-byte `stdout` buffer, freed at exit). Frees: Bob's name, Bob's struct, Alice's struct, and the `stdout` buffer. The difference of 1 is Alice's name. The byte total is 4,096 + 16 + 6 + 16 + 4 = 4,138, which matches exactly.

**Why this is "definitely lost" and not "still reachable":** "still reachable" would mean a pointer to the block still existed at exit (for example a global). Here the only pointer lived inside a block that was freed.

**Fix (not required):** call `free(p->name)` before `free(p)` inside `person_free_partial`.

---

## 3. aliasing_example

Three errors, all with the same cause. Each reports the same history of the same heap block:

```
Block was alloc'd at   malloc (aliasing_example.c:12) <- make_numbers <- main (line 30)
free'd at              free   (aliasing_example.c:38, in main)
```

| # | Valgrind message | Line | Code | Offset in block |
|---|---|---|---|---|
| 1 | Invalid read of size 4 | 42 | `b[2]` read in `printf` | 8 bytes inside a block of size 20 |
| 2 | Invalid write of size 4 | 44 | `b[3] = 1234` | 12 bytes inside a block of size 20 |
| 3 | Invalid read of size 4 | 45 | `b[3]` read in `printf` | 12 bytes inside a block of size 20 |

**Classification:** use-after-free (two invalid reads and one invalid write on freed heap memory).

**Memory object involved:** the single 20-byte block (5 ints) allocated at line 12 in `make_numbers` and returned to `main` as `a`. The address 0x4a92088 is block start 0x4a92080 plus 8, which is `b[2]`. The address 0x4a9208c is the start plus 12, which is `b[3]`.

**Lifetime violation:**
1. Line 30: `a = make_numbers(n)`. `a` owns the block.
2. Line 34: `b = a`. Now `a` and `b` are aliases of one block. The output confirms it: `a=0x4a92080 b=0x4a92080`.
3. Line 38: `free(a)`. The block's lifetime ends. `free` does not change `a` or `b`, so both still hold 0x4a92080 and both are dangling.
4. Lines 42, 44 and 45 use `b` after the lifetime ended. Valgrind's message "free'd" with the stack trace of line 38 is exactly this: the block was released there, and `b` touches it later.

**Why line 40 is not reported:** line 40 prints the value of `b` (`(void *)b`) without reading the memory it points to. Using the pointer value is not an access to the block. Memcheck only reports loads and stores to freed memory, while gcc's compile-time check was stricter and flagged line 40 as well.

**Why the program still "works":** the output shows `reading b[2]=22` and `wrote b[3]=1234`. Both appear to succeed because the freed block is still mapped in the process, so the CPU does not fault. Undefined behavior does not mean a crash. It means no guarantee, and only Valgrind sees the problem.

**Why Valgrind's messages appear before the program's output:** the output was redirected to a file, so `stdout` is fully buffered and is only flushed at exit, while Valgrind writes to `stderr` immediately. This is only an ordering effect in the log and not a different execution order.

**Leak check:** `All heap blocks were freed -- no leaks are possible`. The block is freed exactly once, so there is no leak. This program has a lifetime error and no ownership error.

---

## 4. crash_example

```
Invalid write of size 4
   at main (crash_example.c:32)
 Address 0x0 is not stack'd, malloc'd or (recently) free'd

Process terminating with default action of signal 11 (SIGSEGV)
 Access not within mapped region at address 0x0
   at main (crash_example.c:32)

4,096 bytes in 1 blocks are still reachable in loss record 1 of 1
   at malloc <- _IO_file_doallocate <- ... <- puts <- main (crash_example.c:27)
```

**Classification:** invalid write (NULL pointer dereference) that terminates the process with SIGSEGV.

**Causal chain:**
1. Line 25: `n = 0`.
2. Line 30: `nums = allocate_numbers(n)`. Inside, `if (n <= 0) return NULL;` runs, so no `malloc` happens and `nums` is `NULL`.
3. Line 32: `nums[0] = 42` writes 4 bytes to address 0x0. The program never checked the return value.
4. Page 0 is not mapped into the process. The CPU raises a page fault, the kernel delivers SIGSEGV, and the process terminates by default.

Valgrind's text "Address 0x0 is not stack'd, malloc'd or (recently) free'd" means the address belongs to no stack, no live heap block and no recently freed block. It is the signature of a NULL (or otherwise wild) pointer, as opposed to a use-after-free, where Valgrind would say "free'd" and print where.

**The "still reachable" block is not a bug in this program.** The 4,096 bytes were allocated by `puts` at line 27 for the `stdout` buffer. Normally the C library frees it during a clean exit. Here the process was killed by SIGSEGV, so the exit handlers never ran. "Still reachable" also means a pointer to the block still existed, which is different from the "definitely lost" leak of `heap_example`. The program's own allocation count is zero: `allocate_numbers(0)` never called `malloc`, and `free(nums)` at line 36 was never reached (and `free(NULL)` would have been harmless anyway).

---

## 5. AI Error Documentation

AI explanations are hypotheses. I compared each claim below against the Valgrind output, the source code and the memory maps. Replace the quoted claims with the exact wording from your own AI tool if it differs.

### Example A: "the leak report in crash_example shows a bug in the allocation"

- **AI claim:** the 4,096 bytes leaked in `crash_example` come from `allocate_numbers`, because `nums` is never freed, so the program has a memory leak in addition to the crash.
- **Why it is wrong:** the stack trace of the leaked block ends in `puts` at line 27, through `_IO_file_doallocate`, which is the C library creating the `stdout` buffer. `allocate_numbers(0)` returns NULL before calling `malloc`, so the program allocates nothing itself. The category is also "still reachable", not "definitely lost". The block is only reported because SIGSEGV killed the process before the library could free its buffer.
- **Correction:** the only real error in `crash_example` is the invalid write at line 32. The "leak" is a side effect of the crash.

### Example B: "the freed block still contains the old data, so reading b[2] is safe"

- **AI claim:** after `free(a)`, `b[2]` still holds 22, so the read is harmless and only the write is a problem.
- **Why it is wrong:** that output (`reading b[2]=22`) is what this Valgrind run printed, but Valgrind is a special case. It replaces `malloc` and `free` and keeps freed blocks in a quarantine with its bookkeeping stored outside the block, so the old data survives. The same program compiled and run without Valgrind printed `reading b[2]=1842585187` on glibc 2.39, because the normal allocator reuses the first bytes of a freed block for its own free-list data. The read at line 42 is invalid in both cases, and Valgrind correctly reports it as "Invalid read of size 4".
- **Correction:** the content of freed memory is unspecified. A read of a freed block is undefined behavior even when it returns the old value.

### Example C (from the memory-map task): "Valgrind is the first tool to see the aliasing bug"

- **AI claim:** `aliasing_example.c` compiles cleanly and the use-after-free can only be found at runtime.
- **Why it is wrong:** with gcc 13 and the Makefile's `-Werror`, the build fails with `-Werror=use-after-free` before Valgrind is ever run.
- **Correction:** the compiler detects only this simple, straight-line case. Valgrind is still needed whenever the free and the use are in different functions or depend on runtime data.
