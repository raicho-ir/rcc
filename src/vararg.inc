/* variadic function definitions: va_list layout per target, register save area, va_arg */
enum { VA_NONE, VA_SYSV, VA_WIN, VA_A64L, VA_APPLE, VA_RV };
static int va_mode(void) {
  if (tgt.arch == ARCH_X64) return tgt.os == OS_WINDOWS ? VA_WIN : VA_SYSV;
  if (tgt.arch == ARCH_A64) return tgt.os == OS_LINUX ? VA_A64L : VA_APPLE;
  return VA_RV;
}
static int va_fgp, va_ffp, va_fstk;  /* fixed parameters: integer registers, float registers, stack words */
static uint32_t va_save_slot;
static bool va_has_save;

static void va_count_fixed(Type *ft) {
  Param *p;
  int mode = va_mode(), gmax = mode == VA_WIN ? 4 : mode == VA_SYSV ? 6 : 8, fmax = mode == VA_SYSV || mode == VA_A64L ? 8 : 0;
  int pos = 0;
  va_fgp = va_ffp = va_fstk = 0;
  for (p = ft->params; p; p = p->next, pos++) {
    bool fl = !is_aggregate(unqual(p->ty)) && is_flonum(unqual(p->ty));
    if (mode == VA_WIN) { if (pos < 4) va_fgp++; else va_fstk++; continue; }
    if (fl && fmax) { if (va_ffp < fmax) va_ffp++; else va_fstk++; }
    else if (mode == VA_APPLE) va_fstk++;
    else { if (va_fgp < gmax) va_fgp++; else va_fstk++; }
  }
  if (mode == VA_RV) { /* LP64D: float parameters use fa0..fa7 first */
    va_fgp = 0; va_ffp = 0; va_fstk = 0;
    for (p = ft->params; p; p = p->next) {
      bool fl = !is_aggregate(unqual(p->ty)) && is_flonum(unqual(p->ty));
      if (fl) { if (va_ffp < 8) va_ffp++; else if (va_fgp < 8) va_fgp++; else va_fstk++; }
      else { if (va_fgp < 8) va_fgp++; else va_fstk++; }
    }
  }
}
/* number of extra register parameters a variadic definition declares: integer, then float */
static void va_extras(Type *ft, int *ngp, int *nfp) {
  int mode = va_mode();
  va_count_fixed(ft);
  *ngp = *nfp = 0;
  switch (mode) {
    case VA_SYSV: *ngp = 6 - va_fgp; *nfp = 8 - va_ffp; break;
    case VA_WIN: *ngp = 4 - va_fgp; break;
    case VA_A64L: *ngp = 8 - va_fgp; *nfp = 8 - va_ffp; break;
    case VA_RV: *ngp = 8 - va_fgp; break;
    default: break;
  }
  if (*ngp < 0) *ngp = 0;
  if (*nfp < 0) *nfp = 0;
}

static bool va_uses_record(void) { int m = va_mode(); return m == VA_SYSV || m == VA_A64L; }
static rch_val va_ptr(Node *n) { return va_uses_record() ? gen_expr(n) : gen_addr(n); }
static void st64(rch_val p, int64_t off, rch_val v) { rch_store(B, RCH_PTR, ptr_off(p, off), v, 3); }
static rch_val ld64(rch_val p, int64_t off) { return rch_load(B, RCH_PTR, ptr_off(p, off), 3); }

/* called once in the function prologue with the extra parameter values */
static void va_prologue(rch_block *entry, size_t first_extra, int ngp, int nfp) {
  int mode = va_mode(), i;
  va_has_save = false;
  if (mode == VA_SYSV) {
    rch_val base;
    va_save_slot = rch_func_slot_new(F, 176, 16);
    base = rch_slotaddr(B, va_save_slot);
    for (i = 0; i < ngp; i++) rch_store(B, RCH_I64, ptr_off(base, 8 * (va_fgp + i)), rch_block_arg(entry, first_extra + (size_t)i), 3);
    for (i = 0; i < nfp; i++) rch_store(B, RCH_F64, ptr_off(base, 48 + 16 * (va_ffp + i)), rch_block_arg(entry, first_extra + (size_t)ngp + (size_t)i), 3);
    va_has_save = true;
  } else if (mode == VA_A64L) {
    rch_val base;
    va_save_slot = rch_func_slot_new(F, 192, 16);
    base = rch_slotaddr(B, va_save_slot);
    for (i = 0; i < ngp; i++) rch_store(B, RCH_I64, ptr_off(base, 8 * (va_fgp + i)), rch_block_arg(entry, first_extra + (size_t)i), 3);
    for (i = 0; i < nfp; i++) rch_store(B, RCH_F64, ptr_off(base, 64 + 16 * (va_ffp + i)), rch_block_arg(entry, first_extra + (size_t)ngp + (size_t)i), 3);
    va_has_save = true;
  } else if (mode == VA_WIN) {
    /* the backend spills the four register arguments into their home slots */
    (void)entry; (void)first_extra; (void)ngp; (void)nfp;
  }
}

static rch_val gen_vastart(Node *n) {
  int mode = va_mode();
  rch_val ap = va_ptr(n->lhs), area = rch_argarea(B);
  switch (mode) {
    case VA_SYSV: {
      rch_val base = rch_slotaddr(B, va_save_slot);
      rch_store(B, RCH_I32, ap, iconst(RCH_I32, 8 * va_fgp), 2);
      rch_store(B, RCH_I32, ptr_off(ap, 4), iconst(RCH_I32, 48 + 16 * va_ffp), 2);
      st64(ap, 8, ptr_off(area, 8 * va_fstk));
      st64(ap, 16, base);
      break;
    }
    case VA_A64L: {
      rch_val base = rch_slotaddr(B, va_save_slot);
      st64(ap, 0, ptr_off(area, 8 * va_fstk));
      st64(ap, 8, ptr_off(base, 64));
      st64(ap, 16, ptr_off(base, 192));
      rch_store(B, RCH_I32, ptr_off(ap, 24), iconst(RCH_I32, -(64 - 8 * va_fgp)), 2);
      rch_store(B, RCH_I32, ptr_off(ap, 28), iconst(RCH_I32, -(128 - 16 * va_ffp)), 2);
      break;
    }
    case VA_WIN: st64(ap, 0, ptr_off(area, 8 * (va_fgp + va_fstk))); break;
    case VA_APPLE: st64(ap, 0, ptr_off(area, 8 * va_fstk)); break;
    default: /* RISC-V: the argument registers were spilled just below the stack arguments */
      if (va_fgp < 8) st64(ap, 0, ptr_off(area, -64 + 8 * va_fgp)); else st64(ap, 0, ptr_off(area, 8 * va_fstk));
      break;
  }
  return RCH_NOVAL;
}

/* address of the next variadic argument of type t, advancing ap */
static rch_val gen_vaarg_addr(rch_val ap, Type *t) {
  int mode = va_mode();
  t = unqual(t);
  if (is_aggregate(t) && t->size > 16 && mode != VA_WIN && mode != VA_APPLE) {
    /* passed in memory (SysV, AArch64: pointer to a copy in the register/stack slot) */
  }
  if (mode == VA_SYSV && !is_aggregate(t)) {
    bool fl = is_flonum(t);
    int limit = fl ? 176 : 48, step = fl ? 16 : 8, offs_at = fl ? 4 : 0;
    rch_block *regb = new_block0(), *stkb = new_block0(), *join;
    rch_type jt = RCH_PTR;
    rch_val offs = rch_load(B, RCH_I32, ptr_off(ap, offs_at), 2), cmp, res;
    join = new_block(1, &jt);
    cmp = rch_ult(B, RCH_I32, offs, iconst(RCH_I32, limit - (fl ? 0 : 0) - (fl ? 0 : 0)));
    rch_brif(B, cmp, regb, NULL, 0, stkb, NULL, 0);
    begin_block(regb);
    {
      rch_val off64 = rch_conv(B, RCH_OP_ZEXT, RCH_I64, offs);
      rch_val a = rch_ptradd(B, ld64(ap, 16), off64);
      rch_store(B, RCH_I32, ptr_off(ap, offs_at), rch_add(B, RCH_I32, offs, iconst(RCH_I32, step)), 2);
      rch_br(B, join, &a, 1);
    }
    begin_block(stkb);
    {
      rch_val ov = ld64(ap, 8), a = ov;
      st64(ap, 8, ptr_off(ov, 8));
      rch_br(B, join, &a, 1);
    }
    begin_block(join);
    res = rch_block_arg(join, 0);
    return res;
  }
  if (mode == VA_A64L && !is_aggregate(t)) {
    bool fl = is_flonum(t);
    int offs_at = fl ? 28 : 24, top_at = fl ? 16 : 8, step = fl ? 16 : 8;
    rch_block *regb = new_block0(), *stkb = new_block0(), *join;
    rch_type jt = RCH_PTR;
    rch_val offs = rch_load(B, RCH_I32, ptr_off(ap, offs_at), 2), neg;
    join = new_block(1, &jt);
    neg = rch_slt(B, RCH_I32, offs, iconst(RCH_I32, 0));
    rch_brif(B, neg, regb, NULL, 0, stkb, NULL, 0);
    begin_block(regb);
    {
      rch_val a = rch_ptradd(B, ld64(ap, top_at), rch_conv(B, RCH_OP_SEXT, RCH_I64, offs));
      rch_store(B, RCH_I32, ptr_off(ap, offs_at), rch_add(B, RCH_I32, offs, iconst(RCH_I32, step)), 2);
      rch_br(B, join, &a, 1);
    }
    begin_block(stkb);
    {
      rch_val ov = ld64(ap, 0), a = ov;
      st64(ap, 0, ptr_off(ov, 8));
      rch_br(B, join, &a, 1);
    }
    begin_block(join);
    return rch_block_arg(join, 0);
  }
  {
    /* pointer-style va_list (Win64, Apple, RISC-V) and memory-passed values: consecutive 8-byte slots */
    int sz = t->size > 0 ? t->size : 8;
    rch_val cur = ld64(ap, 0), a = cur;
    if (mode == VA_WIN && is_aggregate(t) && !(sz == 1 || sz == 2 || sz == 4 || sz == 8)) { a = ld64(cur, 0); sz = 8; }
    else if (is_aggregate(t) && sz > 16 && mode != VA_WIN && mode != VA_SYSV && mode != VA_A64L) { a = ld64(cur, 0); sz = 8; }
    else if (t->align > 8 && mode == VA_RV) {
      cur = rch_ptradd(B, cur, iconst(RCH_I64, 8)); /* align to 16 (approximation: slot parity is not tracked) */
      a = cur;
    }
    st64(ap, 0, ptr_off(cur, (sz + 7) / 8 * 8));
    if (a != cur && !(mode == VA_WIN)) return a;
    return a;
  }
}

static rch_val gen_vaarg(Node *n) {
  Type *t = unqual(n->ty);
  rch_val ap = va_ptr(n->lhs), a;
  if (is_aggregate(t) && (va_mode() == VA_SYSV || va_mode() == VA_A64L)) {
    /* aggregates: memory class only (more than 16 bytes) is supported for now */
    rch_val cur;
    int mode = va_mode();
    cur = ld64(ap, mode == VA_SYSV ? 8 : 0);
    st64(ap, mode == VA_SYSV ? 8 : 0, ptr_off(cur, (t->size + 7) / 8 * 8));
    return cur;
  }
  a = gen_vaarg_addr(ap, t);
  if (is_aggregate(t)) return a;
  return load_from(a, t);
}

static rch_val gen_vacopy(Node *n) {
  if (va_uses_record()) rch_memcpy(B, gen_expr(n->lhs), gen_expr(n->rhs), iconst(RCH_I64, va_mode() == VA_SYSV ? 24 : 32));
  else { rch_val d = gen_addr(n->lhs), s = gen_expr(n->rhs); st64(d, 0, s); }
  return RCH_NOVAL;
}
