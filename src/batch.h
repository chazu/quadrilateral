#ifndef QUAD_BATCH_H
#define QUAD_BATCH_H
#include "quad/world.h"
bool qn_same_layout(const QNet *a, const QNet *b, size_t callbacks);
QwStatus qw_stage_world(QWorld *current, QWorld *candidate);
QwStatus qw_publish_world(QWorld **current, QWorld *candidate);
QwStatus qw_stage_sets(QWorld *w, const QnCell *cells, const uint64_t *values, size_t count);
bool qw_isolated(const QWorld *w);
#endif
