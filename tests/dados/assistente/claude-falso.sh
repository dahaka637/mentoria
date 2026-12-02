#!/bin/sh
# Um Claude Code de mentira para os testes da ferramenta (tests/test_agente.c, test_assistente):
# anota os argumentos (uma linha por chamada) em $FALSO_LOG e a entrada em $FALSO_LOG.entrada, e
# imprime a saída em stream-json de um turno (o texto aos pedaços, uma ferramenta, o uso das
# janelas, o fim), sem rede nem conta. Com $FALSO_FALHA, falha como uma CLI sem credencial.
# Com $FALSO_LATIN1, o texto chega com um byte de Latin-1 cru (o "é" de "café") e um surrogate por
# escape do JSON ("\ud800"), sem anotar nada.
if [ -n "$FALSO_LATIN1" ]; then
    cat >/dev/null
    printf '%s\n' '{"type":"system","subtype":"init","session_id":"ignorada","model":"claude-opus-5-5"}'
    printf '%s\n' '{"type":"stream_event","event":{"type":"content_block_start","index":0,"content_block":{"type":"text","text":""}}}'
    printf '{"type":"stream_event","event":{"type":"content_block_delta","index":0,"delta":{"type":"text_delta","text":"caf\351 "}}}\n'
    printf '%s\n' '{"type":"stream_event","event":{"type":"content_block_delta","index":0,"delta":{"type":"text_delta","text":"x\ud800y"}}}'
    printf '%s\n' '{"type":"result","subtype":"success","is_error":false,"result":"","session_id":"ignorada"}'
    exit 0
fi
printf '%s' "$*" | tr '\n' ' ' >>"$FALSO_LOG" && echo >>"$FALSO_LOG"
cat >"$FALSO_LOG.entrada"
case "$*" in
*/usage*)
    printf '%s\n' '{"type":"system","subtype":"init","session_id":"uso","model":"claude-opus-5-5"}'
    printf '%s\n' '{"type":"result","subtype":"success","is_error":false,"num_turns":0,"result":"You are currently using your subscription to power your Claude Code usage\n\nCurrent session: 23% used · resets Nov 24, 7am (America/Sao_Paulo)\nCurrent week (all models): 15% used · resets Nov 30, 1:30pm (America/Sao_Paulo)\nCurrent week (Fable): 3% used · resets Nov 30, 1:30pm (America/Sao_Paulo)\n","session_id":"uso"}'
    exit 0
    ;;
esac
if [ -n "$FALSO_FALHA" ]; then
    echo "Error: Invalid API key · Please run /login" 1>&2
    exit 1
fi
# Com $FALSO_PEDACOS, o texto chega em tantos pedaços de 2 caracteres ("ab"), sem a resposta
# inteira no fim (a ferramenta junta os pedaços): o streaming fragmentado.
if [ -n "$FALSO_PEDACOS" ]; then
    printf '%s\n' '{"type":"system","subtype":"init","session_id":"ignorada","model":"claude-opus-5-5"}'
    printf '%s\n' '{"type":"stream_event","event":{"type":"content_block_start","index":0,"content_block":{"type":"text","text":""}}}'
    awk -v n="$FALSO_PEDACOS" 'BEGIN { for (i = 0; i < n; i++) print "{\"type\":\"stream_event\",\"event\":{\"type\":\"content_block_delta\",\"index\":0,\"delta\":{\"type\":\"text_delta\",\"text\":\"ab\"}}}" }'
    printf '%s\n' '{"type":"result","subtype":"success","is_error":false,"result":"","session_id":"ignorada"}'
    exit 0
fi
printf '%s\n' '{"type":"system","subtype":"init","session_id":"ignorada","model":"claude-opus-5-5"}'
printf '%s\n' '{"type":"stream_event","event":{"type":"content_block_start","index":0,"content_block":{"type":"text","text":""}}}'
printf '%s\n' '{"type":"stream_event","event":{"type":"content_block_delta","index":0,"delta":{"type":"text_delta","text":"Vou "}}}'
printf '%s\n' '{"type":"stream_event","event":{"type":"content_block_delta","index":0,"delta":{"type":"text_delta","text":"olhar o plano."}}}'
printf '%s\n' '{"type":"assistant","message":{"content":[{"type":"text","text":"Vou olhar o plano."},{"type":"tool_use","id":"t1","name":"Bash","input":{"command":"mentoria-agente resumo"}}]}}'
printf '%s\n' '{"type":"user","message":{"content":[{"type":"tool_result","tool_use_id":"t1","is_error":true,"content":"banco ocupado"}]}}'
printf '%s\n' '{"type":"rate_limit_event","rate_limit_info":{"status":"allowed","unifiedWindows":{"five_hour":{"utilization":0.25,"resetsAt":1795503244},"seven_day":{"utilization":0.5,"resetsAt":1795660105}}}}'
printf '%s\n' '{"type":"stream_event","event":{"type":"content_block_start","index":2,"content_block":{"type":"text","text":""}}}'
printf '%s\n' '{"type":"stream_event","event":{"type":"content_block_delta","index":2,"delta":{"type":"text_delta","text":"Pronto: "}}}'
printf '%s\n' '{"type":"stream_event","event":{"type":"content_block_delta","index":2,"delta":{"type":"text_delta","text":"**3 blocos**."}}}'
printf '%s\n' '{"type":"result","subtype":"success","is_error":false,"result":"Vou olhar o plano.\n\nPronto: **3 blocos**.","session_id":"ignorada"}'
