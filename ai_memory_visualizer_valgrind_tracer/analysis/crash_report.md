# Crash Report: crash_example.c

## 1. Description of the crash

Program: `programs/crash_example.c`. Built with `gcc -Wall -Wextra -pedantic -std=gnu89 -g` (no warnings). Run on Linux x86-64, glibc 2.39.

Observed behavior:

- Normal run: the process is terminated by SIGSEGV, shell exit status 139 (128 + signal 11).
- Under Valgrind 3.26.0:

```
Invalid write of size 4
   at main (crash_example.c:32)
 Address 0x0 is not stack'd, malloc'd or (recently) free'd

Process terminating with default action of signal 11 (SIGSEGV)
 Access not within mapped region at address 0x0
```

The faulting instruction, from `objdump -d -S`, is the one generated for line 32 (`nums[0] = 42;`):

```
1286:  mov    -0x8(%rbp),%rax
128a:  movl   $0x2a,(%rax)
```

The first instruction loads the value of `nums` from its stack slot into `%rax`. The second stores the 4-byte constant 0x2a (42) to the address held in `%rax`. Valgrind's address 0x400128A is this same instruction (offset 0x128a).

The crash is a 4-byte store to address 0x0. The line `printf("  requesting n=%d\n", n)` does not appear in the Valgrind log because the output was redirected to a file, so `stdout` was fully buffered and the buffer was lost when the process was killed.

## 2. Root cause analysis

The root cause is that `main` dereferences the return value of `allocate_numbers` without checking it for `NULL`.

Causal chain, in execution order:

| Step | Line | State |
|---|---|---|
| 1 | 25 | `n = 0` (stack, `main` frame) |
| 2 | 24 | `nums = NULL` (stack, `main` frame) |
| 3 | 30 | `allocate_numbers(0)` is called |
| 4 | 9-10 | inside it, `if (n <= 0) return NULL;` is true, so it returns before reaching `malloc` on line 12 |
| 5 | 30 | `nums = NULL` (assignment of the returned value) |
| 6 | 32 | `nums[0] = 42` is evaluated as `*(nums + 0) = 42`, a store of 4 bytes to address 0x0 |
| 7 | CPU | the page containing address 0x0 is not mapped, so the CPU raises a page fault |
| 8 | kernel | no valid mapping exists for that address, so the kernel sends SIGSEGV to the process, whose default action is to terminate it |

Every step follows from the source: `n` is hard-coded to 0, so the early `return NULL` is always taken and the crash occurs on every run. It does not depend on timing, input or allocator state.

The fault itself is not the bug. The bug is the undefined behavior at line 32. The segmentation fault is the observable result of the operating system refusing the access.

## 3. Why the memory access is invalid

- **Which memory:** address 0x0 plus offset `0 * sizeof(int)`, i.e. exactly 0x0.
- **Stack or heap:** neither region holds the target. The variable `nums` is on the stack (in `main`'s frame), and it holds the value NULL. That stack slot is valid and is read correctly. The store goes to the address the pointer holds, which is not in the stack, not in any heap block, and not in any mapped region. No heap block exists in this program at all, because `malloc` on line 12 was never executed. Valgrind states this precisely: "Address 0x0 is not stack'd, malloc'd or (recently) free'd".
- **Category of undefined behavior:** null pointer dereference. In C, applying `*` (or `[]`) to a null pointer is undefined behavior (see also CERT C rule EXP34-C, "Do not dereference null pointers"). It is a different category from use-after-free (where Valgrind would print "free'd" and a deallocation stack trace), buffer overflow (the address would lie just outside a live block) and an uninitialised pointer (here `nums` is explicitly initialised to NULL on line 24, and Valgrind reported no uninitialised-value error).
- **Why it crashes here and not silently:** the C standard does not promise a crash. On Linux x86-64, the lowest page of the address space is deliberately left unmapped so that null dereferences fault. That is why the outcome is deterministic on this platform, but on a system that maps address 0 the same code would not fault.

The line `free(nums)` at line 36 would be harmless (`free(NULL)` is defined as a no-op), but it is never reached.

## 4. Critique of AI-suggested explanations

An AI assistant, asked "why does this program segfault?", typically proposes several causes. I evaluated each against the source code and the Valgrind output. Replace the quoted claims with your own AI tool's exact wording if it differs.

| AI suggestion | Verdict | Reasoning |
|---|---|---|
| "`malloc` failed and returned NULL." | **Incorrect** | `malloc` is never called. The early return on line 10 happens before line 12. A failed `malloc` is only one way to get NULL here, not the one that occurs. |
| "`nums` is an uninitialised pointer." | **Incorrect** | Line 24 initialises it to NULL, and later the return value is assigned. Valgrind with `--track-origins=yes` reported no uninitialised value. The pointer holds a valid, well-defined value, which is NULL. |
| "Stack overflow or stack corruption." | **Incorrect** | Valgrind's output mentions a possible stack overflow, but that paragraph is printed for every SIGSEGV. Here the faulting address is 0x0, not near the stack (stack addresses are around 0x1ffefff...), and the program has no recursion or large arrays. |
| "Buffer overflow writing past the end of `nums`." | **Incorrect** | The write is `nums[0]`, the first element, and the array has no elements. The error is accessing an array that does not exist, not exceeding its bounds. |
| "`nums` is NULL because `allocate_numbers` returns NULL when `n <= 0`, and `main` never checks." | **Correct** | This matches the source (lines 9-10, 30, 32) and the machine code. It is the root cause. |
| "The memory leaks `nums`." | **Irrelevant** | The 4,096 bytes Valgrind lists as still reachable come from `puts` creating the `stdout` buffer (line 27), not from the program's own allocation, and the process was killed before the library could free it. |

AI fixes that are correct:

- Check the return value before using it.
- Make the caller handle the invalid input `n = 0`.

AI fixes that are speculative:

- "Increase the stack size" (unrelated to the cause).
- "Add more error handling around `malloc`" (not where the failure happens).

## 5. Suggested fix (optional)

Labeled as a suggestion: the code was not modified for this analysis.

```
nums = allocate_numbers(n);
if (nums == NULL)
{
    return 1;
}
```

placed between line 30 and line 32. With `n = 0` the program would then exit with status 1 instead of dereferencing NULL. A second option is to choose a positive `n`, because the early return exists on purpose in `allocate_numbers` for non-positive sizes.
