#!/bin/sh
# Um Codex de mentira para os testes da ferramenta (tests/test_agente.c, test_assistente): anota os
# argumentos em $FALSO_LOG e a entrada em $FALSO_LOG.entrada, imprime os eventos do `exec --json`
# de um turno e grava em $CODEX_HOME o arquivo da sessão com o uso das janelas, como o de verdade.
# Com $FALSO_TAGARELA, escreve sem parar e não termina (o teto do `agente testar`), sem anotar nada.
if [ -n "$FALSO_TAGARELA" ]; then
    exec yes "codex-cli 0.162.1"
fi
printf '%s' "$*" | tr '\n' ' ' >>"$FALSO_LOG" && echo >>"$FALSO_LOG"
case "$*" in
*--version*)
    echo "codex-cli 0.162.1"
    exit 0
    ;;
esac
cat >"$FALSO_LOG.entrada"
T=0199a213-81c0-7800-8aa1-bbab2a035a53
printf '%s\n' "{\"type\":\"thread.started\",\"thread_id\":\"$T\"}"
printf '%s\n' '{"type":"turn.started"}'
printf '%s\n' '{"type":"item.started","item":{"id":"item_1","type":"command_execution","command":"bash -lc ls","status":"in_progress"}}'
printf '%s\n' '{"type":"item.completed","item":{"id":"item_1","type":"command_execution","command":"bash -lc ls","aggregated_output":"","exit_code":2,"status":"failed"}}'
printf '%s\n' '{"type":"item.completed","item":{"id":"item_2","type":"agent_message","text":"Li o banco."}}'
printf '%s\n' '{"type":"item.completed","item":{"id":"item_3","type":"agent_message","text":"Plano pronto."}}'
printf '%s\n' '{"type":"turn.completed","usage":{"input_tokens":10,"output_tokens":5}}'
mkdir -p "$CODEX_HOME/sessions/2026/11/24"
printf '%s\n' '{"type":"event_msg","payload":{"type":"token_count","rate_limits":{"primary":{"used_percent":84.0,"window_minutes":300,"resets_at":1795503244},"secondary":{"used_percent":63.0,"window_minutes":10080,"resets_at":1795660105}}}}' \
    >"$CODEX_HOME/sessions/2026/11/24/rollout-2026-11-24T01-51-09-$T.jsonl"
