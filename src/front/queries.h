#ifndef QUAD_FRONT_QUERIES_H
#define QUAD_FRONT_QUERIES_H
#include "front/front.h"

const QfNode *qi_field(Front *f, const QfNode *node, const char *name);
const char *qi_string(Front *f, QIr *ir, const QfNode *node, const char *name);
uint32_t qi_cell_index(const QIr *ir, const char *path);
bool qi_has_role(Front *f, const InstInfo *in, const char *type);
bool qi_structural(Front *f, const InstInfo *in);
const char *qi_keep_string(QIr *ir, const char *text);
bool qi_count(Front *f, const QfNode *node, const char *key, unsigned low, unsigned high,
              unsigned fallback, uint32_t *out);
bool qi_compile_relation(Front *f, QIr *ir, const InstInfo **order);
void qi_relation_text(Buf *b, const QIr *ir);
bool qi_ground_relation(Front *f, QIr *ir, const InstInfo *first);
void qi_recovery(QIr *ir);
void qi_recovery_text(Buf *out, const QIr *ir);
void qi_compose(QIr *ir);
void qi_composition_text(Buf *out, const QIr *ir);
bool qi_compile_facts(Front *f, QIr *ir, const InstInfo **order);
void qi_facts_text(Buf *b, const QIr *ir);
bool qi_compile_rules(Front *f, QIr *ir, const InstInfo **order);
bool qi_feedback(Front *f, QIr *ir, const InstInfo **order);
bool qi_compile_authority(Front *f, QIr *ir, const InstInfo **order);
void qi_authority_text(Buf *out, const QIr *ir);
bool qi_compile_fidelity(Front *f, QIr *ir, const InstInfo **order);
void qi_fidelity_text(Buf *out, const QIr *ir);
bool qi_compile_affine(Front *f, QIr *ir, const InstInfo **order);
void qi_affine_text(Buf *out, const QIr *ir);
bool qi_compile_word(Front *f, QIr *ir, const InstInfo **order);
void qi_word_text(Buf *out, const QIr *ir);
bool qi_compile_ports(Front *f, QIr *ir, const InstInfo **order);
void qi_ports_text(Buf *out, const QIr *ir);
#endif
