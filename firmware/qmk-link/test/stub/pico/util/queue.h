#pragma once
// pico_util 의 queue_t 를 흉내낸다. 시험은 한 스레드라 잠금이 없다.
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
typedef struct { uint8_t *p_buf; uint32_t size, max, wr, rd; } queue_t;
static inline void queue_init(queue_t *q, uint32_t size, uint32_t max)
{ free(q->p_buf); q->p_buf = malloc(size*max); q->size = size; q->max = max; q->wr = q->rd = 0; }
static inline bool queue_try_add(queue_t *q, const void *p)
{ if (q->wr - q->rd >= q->max) return false; memcpy(&q->p_buf[(q->wr++ % q->max)*q->size], p, q->size); return true; }
static inline bool queue_try_remove(queue_t *q, void *p)
{ if (q->wr == q->rd) return false; memcpy(p, &q->p_buf[(q->rd++ % q->max)*q->size], q->size); return true; }
