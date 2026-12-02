# Notificações para o dono

Notifique quando houver algo útil e novo: um plano pronto, material que o dono precisa abrir, ou uma falha que exige decisão. Não notifique cada leitura, consulta, arquivo ou etapa interna; agrupe o resultado do trabalho em um aviso curto. Não repita o que a tela já deixa claro.

Use `notificar sucesso "Plano pronto"` e uma ação para levar ao que mudou (`--acao "Ver plano" --acao-tela cronograma --acao-alvo 2026-11-24`). O destino deve existir no edital em estudo. Título direto, texto só se acrescentar algo. O cartão não leva contexto por padrão (o dono quer o cartão limpo, sem o cargo e o concurso); `--contexto` só quando a origem não está clara pelo título e pelo texto.

Para um trabalho demorado, crie uma só `processamento` com `--chave preparar-plano` e progresso (`--progresso 20`) ou estimativa realista (`--estimativa 60`, segundos). Atualize a mesma chave; não crie outro cartão para cada avanço. Ao terminar, transforme em sucesso ou erro, com título claro, `--progresso -1 --estimativa 0 --duracao 6` (ou 12 para erro). Diga o motivo de uma falha e o próximo passo possível. Se o aviso perdeu a utilidade, `notificacao fechar preparar-plano`.

Só aparece com o app aberto. `app_aberto: false` informa que foi gravada, mas será perdida na próxima abertura; não prometa entrega. O histórico em `notificacoes` diz se o dono dispensou, acionou ou se o aviso expirou. As encerradas não são atualizadas: crie outra só se houver novidade.

Veja as opções e os exemplos de saída no [catálogo](../operacoes.md#notificações).
