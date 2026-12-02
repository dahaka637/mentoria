#!/bin/sh
# Um Gemini CLI de mentira para os testes da ferramenta (tests/test_agente.c, test_assistente):
# anota os argumentos em $FALSO_LOG e imprime os eventos do `--output-format stream-json` de um
# turno (pela documentação pública do Gemini CLI: init, message, tool_use, result).
printf '%s' "$*" | tr '\n' ' ' >>"$FALSO_LOG" && echo >>"$FALSO_LOG"
printf '%s\n' '{"type":"init","session_id":"gem-123","model":"gemini-2.5-pro"}'
printf '%s\n' '{"type":"message","role":"user","content":"pedido"}'
printf '%s\n' '{"type":"message","role":"assistant","content":"Olá, ","delta":true}'
printf '%s\n' '{"type":"tool_use","tool_name":"run_shell_command","tool_id":"x","parameters":{"command":"ls"}}'
printf '%s\n' '{"type":"tool_result","tool_id":"x","status":"success","output":"a"}'
printf '%s\n' '{"type":"message","role":"assistant","content":"tudo certo.","delta":true}'
printf '%s\n' '{"type":"result","status":"success","stats":{}}'
