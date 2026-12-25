/* lex.c - tokenizer (translation phases 1-3) */
#include "rcc.h"
#include <ctype.h>

const char *tok_str(Tok *t) { return xstrndup(t->s, (size_t)t->len); }

bool lex_asm_mode;
static bool is_idstart(int c) { return isalpha(c) || c == '_' || (c == '$' && !lex_asm_mode) || (c & 0x80); }
static bool is_idchar(int c) { return isalnum(c) || c == '_' || (c == '$' && !lex_asm_mode) || (c & 0x80); }

static const struct { const char *s; int p; } puncts[] = {
  {"<<=", P_SHLEQ}, {">>=", P_SHREQ}, {"...", P_ELLIPSIS}, {"->", P_ARROW}, {"++", P_INC}, {"--", P_DEC},
  {"<<", P_SHL}, {">>", P_SHR}, {"<=", P_LE}, {">=", P_GE}, {"==", P_EQ}, {"!=", P_NE}, {"&&", P_ANDAND},
  {"||", P_OROR}, {"+=", P_ADDEQ}, {"-=", P_SUBEQ}, {"*=", P_MULEQ}, {"/=", P_DIVEQ}, {"%=", P_MODEQ},
  {"&=", P_ANDEQ}, {"|=", P_OREQ}, {"^=", P_XOREQ}, {"##", P_HASHHASH}, {NULL, 0}};

/* Remove backslash-newline splices; keep a table so line numbers stay right. */
Tok *lex_buffer(const char *src0, size_t len, int file) {
  char *src = xmalloc(len + 2);
  int *lines = malloc((len + 2) * sizeof(int));
  if (!lines) fatal("out of memory");
  size_t i, n = 0;
  int line = 1;
  Tok head, *cur = &head;
  bool bol = true, sp = false, dirline = false;
  size_t colstart = 0;
  head.next = NULL;
  /* phase 2: splice */
  for (i = 0; i < len; i++) {
    char c = src0[i];
    if (c == '\r') { if (i + 1 < len && src0[i + 1] == '\n') continue; c = '\n'; }
    if (c == '\\') {
      size_t j = i + 1;
      while (j < len && (src0[j] == ' ' || src0[j] == '\t')) j++;
      if (j < len && (src0[j] == '\r' || src0[j] == '\n')) {
        if (src0[j] == '\r' && j + 1 < len && src0[j + 1] == '\n') j++;
        i = j;
        line++;
        continue;
      }
    }
    src[n] = c;
    lines[n] = line;
    n++;
    if (c == '\n') line++;
  }
  src[n] = '\n';
  lines[n] = line;
  n++;
  src[n] = 0;
  lines[n] = line;
  i = 0;
  while (i < n && src[i]) {
    char c = src[i];
    Tok *t;
    size_t st = i;
    if (c == '\n') { bol = true; sp = false; dirline = false; i++; colstart = i; continue; }
    if (lex_asm_mode && c == '#') {
      /* assembler source: '#' starts a comment unless it begins a preprocessor directive */
      if (bol) {
        size_t j = i + 1;
        static const char *const dirs[] = {"define", "include", "if", "ifdef", "ifndef", "else", "elif", "endif", "undef", "error", "warning", "pragma", "line", "include_next", NULL};
        int d, isdir = (src[j] == '\n' || src[j] == 0);
        while (src[j] == ' ' || src[j] == '\t') j++;
        if (src[j] == '\n') isdir = 1;
        for (d = 0; dirs[d] && !isdir; d++) {
          size_t l = strlen(dirs[d]);
          if (!strncmp(src + j, dirs[d], l) && !isalnum((unsigned char)src[j + l]) && src[j + l] != '_') isdir = 1;
        }
        if (isdir) dirline = true; else { while (src[i] && src[i] != '\n') i++; continue; }
      } else if (!dirline) { while (src[i] && src[i] != '\n') i++; continue; }
    }
    if (c == ' ' || c == '\t' || c == '\f' || c == '\v') { sp = true; i++; continue; }
    if (c == '/' && src[i + 1] == '/') { while (src[i] && src[i] != '\n') i++; sp = true; continue; }
    if (c == '/' && src[i + 1] == '*') {
      int sl = lines[i];
      i += 2;
      while (src[i] && !(src[i] == '*' && src[i + 1] == '/')) i++;
      if (!src[i]) { Loc l = {file, sl, 1}; error_at(l, "unterminated comment"); break; }
      i += 2;
      sp = true;
      continue;
    }
    t = xmalloc(sizeof *t);
    t->loc.file = file;
    t->loc.line = lines[i];
    t->loc.col = (int)(i - colstart) + 1;
    t->bol = bol;
    t->sp = sp;
    bol = false;
    sp = false;
    if (isdigit((unsigned char)c) || (c == '.' && isdigit((unsigned char)src[i + 1]))) {
      i++;
      for (;;) {
        if ((src[i] == 'e' || src[i] == 'E' || src[i] == 'p' || src[i] == 'P') && (src[i + 1] == '+' || src[i + 1] == '-')) i += 2;
        else if (is_idchar((unsigned char)src[i]) || src[i] == '.') i++;
        else break;
      }
      t->k = T_NUM;
    } else if (c == '"' || c == '\'' || ((c == 'L' || c == 'u' || c == 'U') && (src[i + 1] == '"' || src[i + 1] == '\''))
               || (c == 'u' && src[i + 1] == '8' && src[i + 2] == '"')) {
      char q;
      if (c == '"' || c == '\'') t->enc = 0;
      else if (c == 'u' && src[i + 1] == '8') { t->enc = '8'; i += 2; }
      else { t->enc = c; i++; }
      q = src[i];
      i++;
      while (src[i] && src[i] != q && src[i] != '\n') {
        if (src[i] == '\\' && src[i + 1] && src[i + 1] != '\n') i++;
        i++;
      }
      if (src[i] != q) error_at(t->loc, "missing terminating %c character", q);
      else i++;
      t->k = q == '"' ? T_STR : T_CHR;
    } else if (is_idstart((unsigned char)c)) {
      i++;
      while (is_idchar((unsigned char)src[i])) i++;
      t->k = T_ID;
    } else {
      int k;
      t->k = T_PUNCT;
      t->p = (unsigned char)c;
      i++;
      for (k = 0; puncts[k].s; k++) {
        size_t l = strlen(puncts[k].s);
        if (!strncmp(src + st, puncts[k].s, l)) { t->p = puncts[k].p; i = st + l; break; }
      }
      /* digraphs */
      if (t->p == '<' && src[i] == ':') { t->p = '['; i++; }
      else if (t->p == ':' && src[i] == '>') { t->p = ']'; i++; }
      else if (t->p == '<' && src[i] == '%') { t->p = '{'; i++; }
      else if (t->p == '%' && src[i] == '>') { t->p = '}'; i++; }
      else if (t->p == '%' && src[i] == ':') { t->p = '#'; i++; }
    }
    t->s = src + st;
    t->len = (int)(i - st);
    cur->next = t;
    cur = t;
  }
  {
    Tok *e = xmalloc(sizeof *e);
    e->k = T_EOF;
    e->loc.file = file;
    e->loc.line = line;
    e->bol = true;
    cur->next = e;
  }
  free(lines);
  return head.next;
}
