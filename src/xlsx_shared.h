/* Worksheet-local shared formulas. Translate only unambiguous A1 operands.
 * A missing or ambiguous master must never turn a cache into a formula. */
typedef struct QwXlsxA1 {
    int col, row, fixed_col, fixed_row;
} QwXlsxA1;

static const char *qw_xlsx_a1(const char *p, QwXlsxA1 *a) {
    a->col = a->row = 0;
    a->fixed_col = *p == '$';
    p += a->fixed_col;
    while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) {
        a->col = a->col * 26 + toupper((unsigned char)*p++) - 'A' + 1;
        if (a->col > 16384) return NULL;
    }
    a->fixed_row = *p == '$';
    p += a->fixed_row;
    if (!a->col || *p < '1' || *p > '9') return NULL;
    while (*p >= '0' && *p <= '9') {
        a->row = a->row * 10 + *p++ - '0';
        if (a->row > 1048576) return NULL;
    }
    return p;
}

static int qw_xlsx_in_group(const QwXlsxCell *base, const QwXlsxCell *cell) {
    QwXlsxA1 first, last;
    const char *p = base->group_range;
    if (!p || !(p = qw_xlsx_a1(p, &first)) || *p != ':' ||
        !(p = qw_xlsx_a1(p + 1, &last)) || *p) return 0;
    return base->column == (size_t)(first.col - 1) &&
           base->row == (size_t)(first.row - 1) &&
           cell->column >= base->column && cell->column < (size_t)last.col &&
           cell->row >= base->row && cell->row < (size_t)last.row;
}

static int qw_xlsx_translate(QwXlsx *xlsx, const QwXlsxCell *base,
                             QwXlsxCell *cell) {
    const char *p = base->formula;
    QwBuffer b;
    int status = QW_STATUS_OK;
    qw_buffer_init(&b);
    while (*p) {
        const char *start = p;
        if (*p == '"') {
            do {
                p = strchr(p + 1, '"');
                if (!p) goto done;
                ++p;
            } while (*p == '"');
        } else if (isalpha((unsigned char)*p) || *p == '$') {
            QwXlsxA1 a;
            const char *end = qw_xlsx_a1(p, &a);
            while (isalnum((unsigned char)*p) || *p == '$' || *p == '_') ++p;
            if (*p == '(') {
                /* Function names such as LOG10 are not cell addresses. */
                if (memchr(start, '$', (size_t)(p - start))) goto done;
            } else if (end && end == p) {
                char letters[4];
                int n = 3;
                if (!a.fixed_col) a.col += (int)(cell->column - base->column);
                if (!a.fixed_row) a.row += (int)(cell->row - base->row);
                if (a.col > 16384 || a.row > 1048576) goto done;
                letters[3] = '\0';
                while (a.col) {
                    --a.col;
                    letters[--n] = (char)('A' + a.col % 26);
                    a.col /= 26;
                }
                status = qw_buffer_appendf(&b, "%s%s%s%d", a.fixed_col ? "$" : "",
                                            letters + n, a.fixed_row ? "$" : "", a.row);
                if (status != QW_STATUS_OK) goto done;
                continue;
            } else goto done;
        } else if (isdigit((unsigned char)*p) || *p == '.') {
            while (isdigit((unsigned char)*p) || *p == '.') ++p;
            if (*p == ':' || (start > base->formula && start[-1] == ':') ||
                isalpha((unsigned char)*p)) goto done;
        } else if (strchr(" +-*/^%&=<>(),:", *p)) ++p;
        else goto done;
        status = qw_buffer_append(&b, start, (size_t)(p - start));
        if (status != QW_STATUS_OK) goto done;
    }
    cell->formula = qw_arena_strndup(xlsx->arena, (const char *)b.data, b.size);
    if (!cell->formula) status = QW_STATUS_ERR_OUT_OF_MEMORY;
done:
    qw_buffer_free(&b);
    return status;
}

static int qw_xlsx_group_order(const void *left, const void *right) {
    const QwXlsxCell *const *a = left, *const *b = right;
    return strcmp((*a)->group, (*b)->group);
}

static int qw_xlsx_resolve_groups(QwXlsx *xlsx, QwXlsxCell *cells, size_t count) {
    size_t i, n = 0;
    const QwXlsxCell **masters = NULL;
    for (i = 0; i < count; ++i)
        if (cells[i].group && cells[i].formula) ++n;
    if (n) {
        masters = qw_arena_alloc(xlsx->arena, n * sizeof(*masters), _Alignof(QwXlsxCell *));
        if (!masters) return QW_STATUS_ERR_OUT_OF_MEMORY;
        n = 0;
        for (i = 0; i < count; ++i)
            if (cells[i].group && cells[i].formula) masters[n++] = cells + i;
        qsort(masters, n, sizeof(*masters), qw_xlsx_group_order);
    }
    for (i = 0; i < count; ++i) {
        QwXlsxCell *cell = cells + i;
        const QwXlsxCell *base = NULL;
        size_t lo = 0, hi = n;
        if (!cell->group || cell->formula) continue;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (strcmp(masters[mid]->group, cell->group) < 0) lo = mid + 1;
            else hi = mid;
        }
        if (*cell->group && lo < n && !strcmp(masters[lo]->group, cell->group) &&
            (lo + 1 == n || strcmp(masters[lo + 1]->group, cell->group)))
            base = masters[lo];
        if (base && qw_xlsx_in_group(base, cell)) {
            int rc = qw_xlsx_translate(xlsx, base, cell);
            if (rc != QW_STATUS_OK) return rc;
        }
        if (!cell->formula)
            qw_xlsx_warn(xlsx, "office/shared_formula_unresolved",
                         "cannot expand this shared formula; only the available cache is retained",
                         cell->reference);
    }
    return QW_STATUS_OK;
}
