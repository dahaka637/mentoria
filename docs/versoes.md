# Versões

O MentorIA segue o [versionamento semântico 2.0.0](https://semver.org/lang/pt-BR/): `MAJOR.MINOR.PATCH`, só números. Este arquivo diz o que cada parte significa aqui, como uma versão é publicada e como o app avisa que saiu uma nova.

## O número

A versão tem uma definição só: `VERSAO`, no começo do `build.sh`. Dali ela chega ao app (o rodapé do menu e a busca de atualizações), à `mentoria-agente` (`--versao`, `estado` e o servidor MCP), aos recursos dos `.exe` do Windows e aos nomes dos arquivos dos releases. O `build.sh` recusa um valor fora de `X.Y.Z`, sem zero à esquerda.

As ABIs das bibliotecas (`MENTORIA_DADOS_ABI` e `MENTORIA_INTERFACE_ABI`, `docs/arquitetura.md`, "Bibliotecas e executáveis") são outra coisa: o resumo dos cabeçalhos, que muda sozinho e só garante que os executáveis e as bibliotecas de um pacote são do mesmo build. Não entram na conta da versão.

## Quando muda cada parte

O que a versão promete é o que quem usa e os agentes enxergam: os dados (o banco, que cada versão migra para a frente), o contrato com os agentes (as operações da `mentoria-agente`, os formatos dos arquivos e as visões estáveis, `brain/API/README.md`, "O que é estável") e o que o app faz.

- **PATCH** (0.2.0 → 0.2.1): correções, sem nada novo. A mesma interface, as mesmas operações e os mesmos formatos; o banco pode receber uma migração que só corrige.
- **MINOR** (0.2.1 → 0.3.0): o que é novo e compatível. Uma funcionalidade, uma operação, um campo ou uma visão nova, uma migração do banco que acrescenta. Um arquivo e um agente feitos para a versão anterior continuam valendo.
- **MAJOR** (0.x → 1.0, 1.x → 2.0): o que quebra o que já existia. Uma operação, um campo ou uma visão estável que sai ou muda de sentido, um formato que deixa de ser aceito, um banco que não migra sozinho. O contrato com os agentes só cresce, então isso é exceção, e as mudanças da versão dizem o que quebrou e o que fazer.

As mesmas regras valem desde a 0.1.0: a MAJOR 0 não autoriza quebrar o contrato.

Voltar a uma versão anterior depois de uma migração não funciona: a versão mais velha recusa abrir o banco ("o banco foi atualizado por uma versão mais nova do MentorIA"). A cópia de antes da migração fica na pasta `backup/` ao lado do banco (`brain/API/banco-de-dados.md`, "Abertura, migrações e cópias de segurança").

## Publicar uma versão

Cada versão publicada é uma etiqueta anotada `vX.Y.Z` no commit dela e um release do GitHub com o nome "MentorIA X.Y.Z", com os dois arquivos de `out/dist/github/` e o `SHA256SUMS`. Uma versão publicada não muda: uma correção é outra versão. Só versões finais vão a release; a busca de atualizações lê o último release publicado.

O [`CHANGELOG.md`](../CHANGELOG.md) tem uma seção por versão, da mais nova para a mais velha, com a data de publicação. O `./build.sh dist` recusa montar os arquivos do release sem a seção da `VERSAO` e grava as notas do release (a seção e como instalar) em `out/dist/github/notas.md`.

1. Suba a `VERSAO` no `build.sh` pela regra acima e escreva a seção dela no `CHANGELOG.md`.
2. `./build.sh check`.
3. `./build.sh dist`: os arquivos, o `SHA256SUMS` e as notas em `out/dist/github/`.
4. O commit, a etiqueta anotada `vX.Y.Z` nele e o push dos dois.
5. O release: `gh release create vX.Y.Z out/dist/github/MentorIA-* out/dist/github/SHA256SUMS --title "MentorIA X.Y.Z" --notes-file out/dist/github/notas.md`.

## A busca de atualizações

O app com janela (as capturas e os testes não) consulta `https://api.github.com/repos/dahaka637/mentoria/releases/latest` dez segundos depois de abrir e, aberto, uma vez por dia; sem resposta (sem rede, o limite da API), tenta de novo dali a uma hora. Lê o `tag_name` (`vX.Y.Z`; qualquer outra coisa é ignorada) e, se ele for mais novo que a própria versão, mostra no rodapé do menu "Versão X.Y.Z disponível" (no menu recolhido, o ícone com a dica), que abre a página do último release no navegador, e uma notificação que aponta para ele (a de fora da janela tem o botão **Ver no GitHub**), uma vez por versão em cada sessão. Nada é baixado nem instalado sozinho: quem usa baixa o arquivo e instala como da primeira vez.

O pedido leva só o que todo acesso a um site leva (o endereço IP e o User-Agent `MentorIA (app de estudo)`). Desliga em Configurações, no pé da tela, em "Procurar atualizações" (a preferência `procurar_atualizacoes`, `brain/API/banco-de-dados.md`): desligada, nenhum pedido sai e o link do menu some.

O código está em `src/app/app_atualizacao.c`; o destino está na lista fechada da rede, em `src/platform/platform_links.c`.
