// agente_saida.c — o JSON da ferramenta: o construtor de texto, o escape de strings e os
// envelopes (brain/API/ferramenta.md, "Envelope"). O JSON das leituras vem pronto do SQLite; o C só
// monta o envelope em volta dele.

// A posição de `needle` em `s`, ou UINT64_MAX (str8_find devolve s.len quando não acha).
static u64 ag_find(Str8 s, Str8 needle)
{
    u64 at = str8_find(s, needle, 0);
    return at < s.len ? at : UINT64_MAX;
}

void ag_buf_str(Ag_Buf *b, Str8 text)
{
    if (text.len > 0) {
        str8_list_push(b->arena, &b->list, text);
    }
}

void ag_buf_cstr(Ag_Buf *b, const char *text) { ag_buf_str(b, str8_cstr(text)); }

void ag_buf_i64(Ag_Buf *b, i64 value)
{
    ag_buf_str(b, str8_fmt(b->arena, "%lld", (long long) value));
}

Str8 ag_buf_done(Ag_Buf *b) { return str8_list_join(b->arena, &b->list, (Str8) {}); }

Str8 ag_json_ascii(Arena *arena, Str8 text, Ag_AsciiCarry *carry)
{
    u64 total = carry->len + text.len;
    u8 *in = PUSH_ARRAY_NO_ZERO(arena, u8, total + 1);
    memcpy(in, carry->bytes, carry->len);
    if (text.len > 0) {
        memcpy(in + carry->len, text.data, text.len);
    }
    // Um caractere começado no fim e ainda sem todos os bytes fica para a próxima chamada.
    u64 hold = 0;
    for (u64 back = 1; back <= 3 && back <= total; back++) {
        u8 c = in[total - back];
        if ((c & 0xC0u) == 0x80u) {
            continue; // um byte de continuação: o começo está antes
        }
        u64 need = c >= 0xF0u ? 4u : c >= 0xE0u ? 3u : c >= 0xC0u ? 2u : 1u;
        hold = need > back ? back : 0u;
        break;
    }
    u64 end = total - hold;
    carry->len = (u32) hold;
    memcpy(carry->bytes, in + end, hold);
    // Até 6 bytes de saída por byte de entrada (o � de um byte inválido).
    u8 *out = PUSH_ARRAY_NO_ZERO(arena, u8, end * 6u + 1u);
    u64 len = 0;
    static const char hex[] = "0123456789abcdef";
    for (u64 i = 0; i < end;) {
        if (in[i] < 0x80u) {
            out[len++] = in[i++];
            continue;
        }
        UTF8Decode d = utf8_decode(in + i, end - i);
        i += d.size;
        u32 units[2] = {d.codepoint, 0};
        u32 count = 1;
        if (d.codepoint >= 0x10000u) {
            u32 v = d.codepoint - 0x10000u;
            units[0] = 0xD800u + (v >> 10u);
            units[1] = 0xDC00u + (v & 0x3FFu);
            count = 2;
        }
        for (u32 k = 0; k < count; k++) {
            out[len++] = '\\';
            out[len++] = 'u';
            out[len++] = (u8) hex[(units[k] >> 12u) & 0xFu];
            out[len++] = (u8) hex[(units[k] >> 8u) & 0xFu];
            out[len++] = (u8) hex[(units[k] >> 4u) & 0xFu];
            out[len++] = (u8) hex[units[k] & 0xFu];
        }
    }
    out[len] = 0;
    return str8(out, len);
}

// Uma string JSON com o escape do RFC 8259. Bytes que não são UTF-8 válido viram U+FFFD: a saída
// é sempre JSON válido, mesmo que um texto do banco (editado por fora) não seja.
void ag_buf_json_string(Ag_Buf *b, Str8 text)
{
    ag_buf_cstr(b, "\"");
    u64 run = 0;
    u64 i = 0;
    while (i < text.len) {
        u8 c = text.data[i];
        const char *esc = nullptr;
        char hex[8];
        u64 width = 1;
        if (c == '"') {
            esc = "\\\"";
        } else if (c == '\\') {
            esc = "\\\\";
        } else if (c == '\n') {
            esc = "\\n";
        } else if (c == '\r') {
            esc = "\\r";
        } else if (c == '\t') {
            esc = "\\t";
        } else if (c < 0x20 || c == 0x7F) {
            snprintf(hex, sizeof hex, "\\u%04x", c);
            esc = hex;
        } else if (c >= 0x80) {
            // O comprimento da sequência e se ela é válida (o resto do texto confere por inteiro).
            u64 need = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC2 ? 2 : 0;
            bool valid =
                need > 0 && i + need <= text.len && utf8_is_valid(str8(text.data + i, need));
            if (valid) {
                width = need;
            } else {
                esc = "\xEF\xBF\xBD";
            }
        }
        if (esc != nullptr) {
            ag_buf_str(b, str8(text.data + i - run, run));
            ag_buf_cstr(b, esc);
            run = 0;
            i += 1;
        } else {
            run += width;
            i += width;
        }
    }
    ag_buf_str(b, str8(text.data + text.len - run, run));
    ag_buf_cstr(b, "\"");
}

const char *ag_code_name(Ag_Code code)
{
    switch (code) {
    case AG_OK:
        return "ok";
    case AG_DADO_INVALIDO:
        return "dado_invalido";
    case AG_USO:
        return "uso";
    case AG_OCUPADO:
        return "ocupado";
    case AG_CONFLITO:
        return "conflito";
    case AG_NAO_ENCONTRADO:
        return "nao_encontrado";
    case AG_BANCO:
        return "banco";
    }
    return "banco";
}

static void ag_ctx_output(Ag_Ctx *ctx, Str8 text)
{
    if (ctx->out_text != nullptr) {
        *ctx->out_text = text;
    } else {
        ctx->io->write_out(ctx->io->user, text);
    }
}

static void ag_envelope_head(Ag_Ctx *ctx, Ag_Buf *b, bool ok)
{
    ag_buf_cstr(b, ok ? "{\"ok\":true,\"operacao\":" : "{\"ok\":false,\"operacao\":");
    ag_buf_json_string(b, str8_cstr(ctx->op != nullptr ? ctx->op->name : ""));
}

static void ag_envelope_edital(Ag_Ctx *ctx, Ag_Buf *b)
{
    ag_buf_cstr(b, ",\"edital\":");
    if (ctx->cargo.len > 0) {
        ag_buf_json_string(b, ctx->cargo);
    } else {
        ag_buf_cstr(b, "null");
    }
}

int ag_emit_read(Ag_Ctx *ctx, const Str8 *records, u64 count, bool as_array, i64 total, Str8 next)
{
    Ag_Buf head = {.arena = ctx->arena};
    Ag_Buf out = {.arena = ctx->arena};
    ag_envelope_head(ctx, &head, true);
    ag_envelope_edital(ctx, &head);
    ag_buf_cstr(&head, ",\"revisao\":");
    ag_buf_i64(&head, ctx->revision);
    if (total >= 0) {
        ag_buf_cstr(&head, ",\"total\":");
        ag_buf_i64(&head, total);
    }
    if (as_array) {
        ag_buf_cstr(&head, ",\"proximo\":");
        if (next.len > 0) {
            ag_buf_json_string(&head, next);
        } else {
            ag_buf_cstr(&head, "null");
        }
    }
    if (ctx->args.jsonl && ctx->out_text == nullptr) {
        // Uma linha por registro; a última é o envelope sem "dados".
        for (u64 i = 0; i < count; i++) {
            ag_buf_str(&out, records[i]);
            ag_buf_cstr(&out, "\n");
        }
        ag_buf_str(&out, ag_buf_done(&head));
        ag_buf_cstr(&out, "}\n");
        ag_ctx_output(ctx, ag_buf_done(&out));
        return AG_OK;
    }
    ag_buf_str(&out, ag_buf_done(&head));
    ag_buf_cstr(&out, ",\"dados\":");
    if (as_array) {
        ag_buf_cstr(&out, "[");
        for (u64 i = 0; i < count; i++) {
            if (i > 0) {
                ag_buf_cstr(&out, ",");
            }
            ag_buf_str(&out, records[i]);
        }
        ag_buf_cstr(&out, "]");
    } else {
        ag_buf_str(&out, count > 0 ? records[0] : S8("null"));
    }
    ag_buf_cstr(&out, "}\n");
    ag_ctx_output(ctx, ag_buf_done(&out));
    return AG_OK;
}

int ag_emit_write(Ag_Ctx *ctx, Str8 result)
{
    Ag_Buf b = {.arena = ctx->arena};
    ag_envelope_head(ctx, &b, true);
    ag_envelope_edital(ctx, &b);
    ag_buf_cstr(&b, ",\"revisao\":");
    ag_buf_i64(&b, ctx->revision);
    ag_buf_cstr(&b, ",\"resultado\":");
    ag_buf_str(&b, result.len > 0 ? result : S8("{}"));
    ag_buf_cstr(&b, "}\n");
    ag_ctx_output(ctx, ag_buf_done(&b));
    return AG_OK;
}

int ag_emit_error(Ag_Ctx *ctx, Ag_Code code, Str8 message, Str8 extra)
{
    Ag_Buf b = {.arena = ctx->arena};
    ag_envelope_head(ctx, &b, false);
    ag_buf_cstr(&b, ",\"erro\":{\"codigo\":");
    ag_buf_json_string(&b, str8_cstr(ag_code_name(code)));
    ag_buf_cstr(&b, ",\"mensagem\":");
    ag_buf_json_string(&b, message);
    ag_buf_str(&b, extra); // membros a mais já escritos (",\"falhas\":[...]"), ou nada
    ag_buf_cstr(&b, "}}\n");
    ag_ctx_output(ctx, ag_buf_done(&b));
    return (int) code;
}

Ag_Code ag_failure_code(const Ag_Ctx *ctx)
{
    if (ctx->db == nullptr) {
        return AG_DADO_INVALIDO;
    }
    switch (db_last_failure(ctx->db)) {
    case DB_FAILURE_BUSY:
        return AG_OCUPADO;
    case DB_FAILURE_DATABASE:
        return AG_BANCO;
    case DB_FAILURE_CONFLICT:
        return AG_CONFLITO;
    case DB_FAILURE_DATA:
        break;
    }
    return AG_DADO_INVALIDO;
}

int ag_emit_db_error(Ag_Ctx *ctx, Str8 message)
{
    return ag_emit_error(ctx, ag_failure_code(ctx), message, (Str8) {});
}
