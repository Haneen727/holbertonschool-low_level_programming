# Singly Linked Lists

This directory contains C functions that work with singly linked lists, using the `list_t` structure defined in `lists.h`.

## Data structure

```
typedef struct list_s
{
	char *str;
	unsigned int len;
	struct list_s *next;
} list_t;
```

- `str`: a malloc'ed string
- `len`: the length of the string
- `next`: pointer to the next node (`NULL` marks the end of the list)

## Files

| File | Description |
|---|---|
| `lists.h` | Header file with the `list_t` structure and function prototypes |
| `0-print_list.c` | `size_t print_list(const list_t *h);` prints all the elements of a list and returns the number of nodes |
| `1-list_len.c` | `size_t list_len(const list_t *h);` returns the number of elements in a list |
| `2-add_node.c` | `list_t *add_node(list_t **head, const char *str);` adds a new node (with a duplicated string) at the beginning of a list |
| `3-add_node_end.c` | `list_t *add_node_end(list_t **head, const char *str);` adds a new node (with a duplicated string) at the end of a list |
| `4-free_list.c` | `void free_list(list_t *head);` frees a list, including the duplicated string of each node |

## Task 0: print_list

- Prints each node as `[len] str` on its own line.
- If `str` is `NULL`, prints `[0] (nil)`.
- Returns the number of nodes. `print_list(NULL)` prints nothing and returns 0.

## Compilation

```
gcc -Wall -pedantic -Werror -Wextra -std=gnu89 0-main.c 0-print_list.c -o a
```

## Example

```
[5] Hello
[5] World
-> 2 elements

[0] (nil)
[5] World
-> 2 elements
```

## Author

Haneen727
