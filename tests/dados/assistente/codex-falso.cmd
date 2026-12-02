@echo off
rem Um Codex de mentira para o teste do Windows (tests/test_agente.c, test_assistente_cmd): um .cmd,
rem como o codex.cmd que o npm instala, que o runner lança pelo cmd.exe. Anota os argumentos em
rem %FALSO_LOG% e a entrada em %FALSO_LOG%.entrada, e imprime os eventos do `exec --json` de um turno.
setlocal
echo(%*>>"%FALSO_LOG%"
more >"%FALSO_LOG%.entrada"
echo {"type":"thread.started","thread_id":"0199a213-81c0-7800-8aa1-bbab2a035a53"}
echo {"type":"turn.started"}
echo {"type":"item.completed","item":{"id":"item_2","type":"agent_message","text":"Li o banco."}}
echo {"type":"turn.completed","usage":{"input_tokens":10,"output_tokens":5}}
exit /b 0
