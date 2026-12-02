# Dados de teste do JPEG

Arquivos do `tests/test_jpeg.c`, gerados por `gerar.py` (da raiz do repositório:
`python3 -I tests/dados/jpeg/gerar.py`; precisa do Pillow e do `cjpeg`, os dois com a
libjpeg-turbo). Os arquivos são o registro: o teste não regera nada.

- `<nome>.jpg` e a saída esperada do Pillow (`Image.open(...).convert("RGB")`) em PNG RGB:
  `<nome>.png` no tamanho cheio e `<nome>-<n>.png` reduzida por n (o `draft` do Pillow, nas
  reduções em que cada lado tem pelo menos n pixels). Tolerância zero.
- As duas do tamanho das miniaturas do YouTube (`mq-320x180`, baseline, e `hq-480x360-prog`,
  progressiva) têm só o CRC-32 dos pixels, na tabela `test_crc_references` do teste (o
  `gerar.py` imprime as linhas), para o repositório não levar 500 KB de PNG.
- A imagem é sintética (gradientes, um disco de borda dura, listras de um pixel e ruído), 37 × 29
  na maioria: dimensões ímpares, que não fecham blocos nem MCUs.

| Arquivo | O que exercita |
|---|---|
| `base-444`, `base-422`, `base-420` | baseline nas subamostragens comuns (Pillow) |
| `base-440`, `mista`, `croma-maior` | 4:4:0, Y 2×1 + Cb 1×2 + Cr 1×1, croma com mais amostras que a luma (`cjpeg -sample`) |
| `cinza`, `cinza-2x2`, `prog-cinza` | um componente, inclusive com fatores 2×2 |
| `prog-420`, `prog-444`, `prog-script` | progressivo: o roteiro padrão e um próprio (DC sem entrelaçar, aproximações sucessivas em vários níveis) |
| `reinicio-420`, `prog-reinicio` | intervalos de reinício (1 MCU no baseline, 3 no progressivo) |
| `preenchimento` | o `reinicio-420` com bytes 0xFF de preenchimento antes de todo marcador |
| `rgb`, `ids-rgb`, `adobe-ycc` | RGB pelo APP14 da Adobe, RGB pelos identificadores 'R', 'G', 'B', YCbCr pelo APP14 sem JFIF |
| `dqt16`, `sequencial-3-scans` | tabelas de quantização de 16 bits (SOF1); sequencial em duas varreduras |
| `minusculo-420`, `estreito-422`, `pixel` | 3 × 5, 4 × 7 e 1 × 1: croma com até 2 amostras (sem interpolação, como na libjpeg) |
| `aritmetico`, `sem-perdas`, `12-bits`, `411`, `cmyk` | fora do escopo: têm de virar erro |
