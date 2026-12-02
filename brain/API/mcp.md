# Servidor MCP

`mentoria-agente mcp` expõe as operações como ferramentas MCP, por stdio (JSON-RPC 2.0, uma mensagem por linha). Um cliente que fala MCP (Claude Code, Codex, Gemini CLI e outros) chama as operações como ferramentas, sem montar a linha de comando, e recebe o mesmo envelope JSON. A linha de comando continua valendo: o MCP é outra porta para as mesmas operações, com as mesmas regras ([README.md](README.md#regras)).

## Registrar

O servidor abre **um banco** ao começar e fica nele até o fim: sem `--banco`, o do dono. Para ensaiar, registre outro servidor, com `--banco` apontando a cópia (`mentoria-agente copia` devolve o caminho).

Claude Code, na pasta em que você trabalha (grava `.mcp.json`, que vale para quem abrir essa pasta):

```bash
claude mcp add --scope project mentoria -- mentoria-agente mcp
```

Ou o arquivo, na raiz dela:

```json
{"mcpServers": {"mentoria": {"command": "mentoria-agente", "args": ["mcp"]}}}
```

Codex (grava em `~/.codex/config.toml`):

```bash
codex mcp add mentoria -- mentoria-agente mcp
```

```toml
[mcp_servers.mentoria]
command = "mentoria-agente"
args = ["mcp"]
```

Gemini CLI (em `~/.gemini/settings.json`, ou no `.gemini/settings.json` da pasta):

```json
{"mcpServers": {"mentoria": {"command": "mentoria-agente", "args": ["mcp"]}}}
```

Se o cliente não herdar o `PATH` do shell, use o caminho absoluto (`/home/<usuário>/.local/bin/mentoria-agente`). No Windows, o `mentoria-agente.exe` da pasta do pacote.

## As ferramentas

- **Uma por operação**, menos o próprio `mcp`: o nome da operação com `_` no lugar do espaço (`estado`, `edital_ativar`, `dia_definir`, `bloco_mover`, `pedido_concluir`...). A descrição é o resumo da operação, com a classe entre parênteses; o `inputSchema` sai da mesma tabela do `operacoes` ([operacoes.md](operacoes.md)).
- **Os parâmetros** têm o nome da operação, sem `--`: `{"ordenar": "acerto", "limite": 10}`. Um parâmetro sem valor é `true` (`{"conteudo": true}`). Os posicionais vão em `argumentos`, uma lista: `{"argumentos": ["2026-11-24"]}`. `edital` lê outro cargo, como na linha de comando.
- **O banco e os arquivos.** O banco é o do servidor: um `banco` por chamada é recusado (-32602), para que uma chamada não grave no banco do servidor enquanto você pensa que ensaia. O `-` no lugar de um arquivo também é recusado, porque o stdin é o canal do protocolo: passe o caminho do arquivo (absoluto, ou relativo à pasta em que o servidor começou).
- **O servidor restrito** (`mcp --restrito`, o do perfil restrito do chat do app): sem as operações só do dono (`agente_registrar`, `agente_padrao`, `agente_perfil`, `agente_testar`, `agente_remover`, `assistente_enviar`, `assistente_rodar` e `copia`), que nem aparecem na lista (chamadas, -32602), e os arquivos lidos (`importar`, `validar`, `dia_definir`) só da pasta do banco, com os links resolvidos: escreva o JSON no brain e passe o caminho dele. Os arquivos que o JSON cita (o `.md` de uma nota, as imagens) vêm da pasta do caminho resolvido, e o `brain_preparar` recusa uma pasta do brain que seja um link para fora dele.
- **`annotations`**: `readOnlyHint: true` nas de leitura e `false` nas de escrita; nas destrutivas (`bloco_remover`), também `destructiveHint: true`. O cliente pode pedir confirmação por elas.
- **O resultado** é o envelope de sempre, como texto (`content[0].text`). Um erro da operação vira `isError: true`, com o envelope de erro dentro: leia `erro.codigo` (no MCP não há código de saída).

Métodos: `initialize`, `ping`, `tools/list` e `tools/call`; as notificações não têm resposta. Erros do protocolo: -32700 (a linha não é JSON), -32601 (método desconhecido), -32602 (o adaptador não entendeu a chamada: sem o nome, ferramenta desconhecida, argumentos que não são um objeto ou de tipo não aceito). Uma opção que a operação recusa (desconhecida, valor inválido) não é erro do protocolo: volta no `result` com `isError: true` e o envelope com `erro.codigo: "uso"`.

## Uma sessão

`→` é o que o cliente manda; `←`, a resposta (os envelopes, cortados com `…`):

```
→ {"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26","capabilities":{},"clientInfo":{"name":"teste","version":"1"}}}
← {"jsonrpc":"2.0","id":1,"result":{"protocolVersion":"2025-03-26","capabilities":{"tools":{}},"serverInfo":{"name":"mentoria-agente","version":"0.1.0"}}}
→ {"jsonrpc":"2.0","method":"notifications/initialized"}
→ {"jsonrpc":"2.0","id":2,"method":"tools/call","params":{"name":"topicos","arguments":{"ordenar":"acerto","limite":1,"campos":"chave,acerto"}}}
← {"jsonrpc":"2.0","id":2,"result":{"content":[{"type":"text","text":"{\"ok\":true,\"operacao\":\"topicos\",…,\"total\":164,…,\"dados\":[{\"chave\":\"…/compreensao-interpretacao\",\"acerto\":0.0}]}\n"}],"isError":false}}
→ {"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"dia","arguments":{"argumentos":["2030-01-01"]}}}
← {"jsonrpc":"2.0","id":3,"result":{"content":[{"type":"text","text":"{\"ok\":false,\"operacao\":\"dia\",\"erro\":{\"codigo\":\"nao_encontrado\",\"mensagem\":\"não há plano para 2030-01-01 (veja: cronograma)\"}}\n"}],"isError":true}}
→ {"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"estado","arguments":{"banco":"/tmp/ensaio.db"}}}
← {"jsonrpc":"2.0","id":4,"error":{"code":-32602,"message":"tools/call: o banco é o do servidor (o --banco com que ele começou); para outro banco, outro servidor"}}
```

Para testar à mão, mande as linhas pelo stdin: `printf '%s\n' '<linha 1>' '<linha 2>' | mentoria-agente mcp --banco /tmp/ensaio.db`.
