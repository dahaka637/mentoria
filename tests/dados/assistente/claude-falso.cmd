@echo off
rem Um Claude Code de mentira para o teste do Windows (tests/test_agente.c, test_assistente_cmd): um
rem .cmd, como o claude.cmd que o npm instala, que o runner lança pelo cmd.exe. Anota os argumentos
rem em %FALSO_LOG% (uma linha por chamada) e a entrada em %FALSO_LOG%.entrada, guarda o conteúdo dos
rem arquivos do turno (--mcp-config e --append-system-prompt-file) em %FALSO_LOG%.mcp.json e
rem %FALSO_LOG%.sistema.md e imprime um turno em stream-json. Com %FALSO_FALHA%, falha antes de
rem começar (sem a linha init), como uma CLI sem credencial; com %FALSO_SEM_SESSAO%, um --resume
rem falha como o Claude de verdade com uma sessão que ele não tem.
setlocal
echo(%*>>"%FALSO_LOG%"
more >"%FALSO_LOG%.entrada"
set RETOMA=
:args
if "%~1"=="" goto saida
if "%~1"=="--mcp-config" more <"%~2" >"%FALSO_LOG%.mcp.json"
if "%~1"=="--append-system-prompt-file" more <"%~2" >"%FALSO_LOG%.sistema.md"
if "%~1"=="--resume" set RETOMA=1
shift
goto args
:saida
if defined FALSO_FALHA (
    echo Error: Invalid API key - Please run /login 1>&2
    exit /b 1
)
if defined FALSO_SEM_SESSAO if defined RETOMA (
    echo No conversation found with session ID: x 1>&2
    echo {"type":"result","subtype":"error_during_execution","is_error":true,"num_turns":0,"session_id":"x","errors":["No conversation found with session ID: x"]}
    exit /b 1
)
echo {"type":"system","subtype":"init","session_id":"ignorada","model":"claude-opus-5-5"}
echo {"type":"stream_event","event":{"type":"content_block_start","index":0,"content_block":{"type":"text","text":""}}}
echo {"type":"stream_event","event":{"type":"content_block_delta","index":0,"delta":{"type":"text_delta","text":"Pronto."}}}
echo {"type":"result","subtype":"success","is_error":false,"result":"Pronto.","session_id":"ignorada"}
exit /b 0
