# Exemplos oficiais de Markdown

Lidos pelo `tests/test_markdown.c` em tempo de execução (da raiz do repositório). Estão como
foram baixados; não edite. Origem e SHA-256 também em `docs/dependencias.md`.

- `commonmark-0.31.2/spec.json`: os 652 exemplos do spec do CommonMark 0.31.2,
  https://spec.commonmark.org/0.31.2/spec.json (CC BY-SA 4.0, John MacFarlane), SHA-256
  `d431b29d97b6f73e69d547109cf5081578fac931e72afe95639ebe766c1b2a20`.
- `gfm-0.29.0.gfm.14/spec.txt`: o spec do GFM (github.github.com/gfm) da tag `0.29.0.gfm.14` de
  github.com/github/cmark-gfm, `test/spec.txt` (CC BY-SA 4.0), SHA-256
  `7d8e5814befec287ac116786d81ff14e0adc9b13295b4494649e995408fd871c`. O teste roda só os 24
  exemplos das extensões (`example table`, `autolink`, `strikethrough`, `tagfilter` e os das
  listas de tarefa, marcados `disabled`); os demais são do CommonMark 0.29, superados pelo
  0.31.2.
- `gfm-0.29.0.gfm.14/extensions.txt`: os 30 testes de extensões do cmark-gfm (tabelas, tachado,
  autolinks, filtro de tags, notas de rodapé, listas de tarefa), `test/extensions.txt` da mesma
  tag (CC BY-SA 4.0), SHA-256 `a2a45e98be9fca95f564f927265a0f63beea6cae5369d1cf4bde44caa51b2a3a`.
