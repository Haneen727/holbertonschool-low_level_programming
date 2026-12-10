#include <stdlib.h>
#include <string.h>
#include "session.h"

session_t *session_create(const char *id, unsigned int uid,
	const unsigned char *data, size_t data_len)
{
	session_t *s;
	size_t id_size;

	if (!id || (!data && data_len > 0))
		return NULL;

	s = (session_t *)malloc(sizeof(*s));
	if (!s)
		return NULL;

	s->uid = uid;
	s->data = NULL;
	s->data_len = 0;

	id_size = strlen(id) + 1;
	s->id = (char *)malloc(id_size);
	if (!s->id) {
		session_destroy(s);
		return NULL;
	}
	memcpy(s->id, id, id_size);

	if (!session_set_data(s, data, data_len)) {
		session_destroy(s);
		return NULL;
	}

	return s;
}

int session_set_data(session_t *s, const unsigned char *data, size_t data_len)
{
	unsigned char *copy = NULL;

	if (!s || (!data && data_len > 0))
		return 0;

	if (data_len > 0) {
		copy = (unsigned char *)malloc(data_len);
		if (!copy)
			return 0;
		memcpy(copy, data, data_len);
	}

	free(s->data);
	s->data = copy;
	s->data_len = data_len;
	return 1;
}

void session_destroy(session_t *s)
{
	if (!s)
		return;

	free(s->id);
	free(s->data);
	free(s);
}
