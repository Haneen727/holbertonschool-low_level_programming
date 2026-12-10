#include "hash_tables.h"

/**
 * create_node - creates a new hash node
 * @key: the key
 * @value: the value (already duplicated)
 *
 * Return: pointer to the new node, or NULL if it failed
 */
static hash_node_t *create_node(const char *key, char *value)
{
	hash_node_t *new;

	new = malloc(sizeof(hash_node_t));
	if (new == NULL)
		return (NULL);

	new->key = strdup(key);
	if (new->key == NULL)
	{
		free(new);
		return (NULL);
	}

	new->value = value;
	new->next = NULL;

	return (new);
}

/**
 * hash_table_set - adds an element to the hash table
 * @ht: the hash table
 * @key: the key, cannot be an empty string
 * @value: the value associated with the key, will be duplicated
 *
 * Return: 1 if it succeeded, 0 otherwise
 */
int hash_table_set(hash_table_t *ht, const char *key, const char *value)
{
	hash_node_t *node, *new;
	unsigned long int index;
	char *val_copy;

	if (ht == NULL || key == NULL || *key == '\0' || value == NULL)
		return (0);

	val_copy = strdup(value);
	if (val_copy == NULL)
		return (0);

	index = key_index((const unsigned char *)key, ht->size);
	for (node = ht->array[index]; node != NULL; node = node->next)
	{
		if (strcmp(node->key, key) == 0)
		{
			free(node->value);
			node->value = val_copy;
			return (1);
		}
	}

	new = create_node(key, val_copy);
	if (new == NULL)
	{
		free(val_copy);
		return (0);
	}

	new->next = ht->array[index];
	ht->array[index] = new;

	return (1);
}
