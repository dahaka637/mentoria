#!/usr/bin/env python3
"""gerar_exemplo_tutorial.py — o banco de exemplo do tutorial de primeiro uso.

O passeio pelos módulos (src/app/app_tutorial.c) mostra o app em uso com um concurso fictício, que
só existe nele: um banco embutido no programa, aberto em memória (Db_OpenOptions.image), que nunca
toca o banco de quem usa. Este script monta esse banco do zero, sem dado de ninguém:

  1. escreve, numa pasta temporária, os arquivos de um concurso inventado (a Prefeitura de Vila
     Aurora, Assistente Administrativo) nos formatos de importação do app: o edital, o plano de
     duas semanas, os materiais, as notas, as questões com as baterias e os simulados e as
     observações da Evolução;
  2. escreve o roteiro de quem estudou até "hoje" (quarta, 17/03/2027): os tópicos marcados, os
     materiais estudados, as respostas das baterias, os blocos concluídos, as notas revisadas e o
     primeiro simulado entregue; o primeiro bloco de hoje fica pela metade (o passeio o abre);
  3. roda o mentoria-headless com o roteiro e grava o banco (--gravar);
  4. registra um agente e uma conversa de exemplo, o dia que o tutorial trata como hoje
     (configuracao.tutorial_hoje) e deixa só o primeiro cartão do Edital aberto;
  5. sai do modo WAL (a memória não tem o -wal), compacta e comprime: assets/tutorial/exemplo.db.z
     é o tamanho do banco (8 bytes, little-endian) seguido do fluxo zlib.

Uso (da raiz do repositório, depois de ./build.sh):
    python3 scripts/gerar_exemplo_tutorial.py [out/debug/bin/mentoria-headless]
"""

import json
import random
import sqlite3
import struct
import subprocess
import sys
import tempfile
import zlib
from datetime import date, timedelta
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
SAIDA = RAIZ / "assets" / "tutorial" / "exemplo.db.z"
HOJE = date(2027, 3, 17)  # quarta-feira
CARGO = "vila-aurora-2027/assistente-administrativo"
AUTOR = "claude"


def item(*partes):
    return "/".join((CARGO,) + partes)


# ---- O edital -----------------------------------------------------------------------------------

# matéria: (chave, nome, ícone, questões, valor em centésimos, [(assunto, nome, [(tópico, nome)])])
MATERIAS = [
    ("lingua-portuguesa", "Língua Portuguesa", "feather-pointed", 10, 30, [
        ("interpretacao", "Interpretação de textos", [
            ("compreensao", "Compreensão e interpretação"),
            ("generos", "Tipologia e gêneros textuais"),
            ("coesao", "Coesão e coerência"),
        ]),
        ("ortografia", "Ortografia e acentuação", [
            ("grafia", "Grafia das palavras"),
            ("acentuacao", "Acentuação gráfica"),
            ("hifen", "Uso do hífen"),
        ]),
        ("classes", "Classes de palavras", [
            ("verbos", "Tempos e modos verbais"),
            ("pronomes", "Pronomes e colocação pronominal"),
        ]),
        ("sintaxe", "Sintaxe", [
            ("concordancia", "Concordância verbal e nominal"),
            ("regencia-crase", "Regência e crase"),
            ("pontuacao", "Pontuação"),
        ]),
    ]),
    ("raciocinio-logico", "Raciocínio Lógico", "calculator", 8, 25, [
        ("proposicoes", "Lógica proposicional", [
            ("conectivos", "Conectivos e tabelas-verdade"),
            ("equivalencias", "Equivalências e negações"),
        ]),
        ("aritmetica", "Problemas aritméticos", [
            ("porcentagem", "Porcentagem"),
            ("proporcao", "Razão, proporção e regra de três"),
        ]),
        ("contagem", "Contagem e probabilidade", [
            ("principio-contagem", "Princípio fundamental da contagem"),
            ("probabilidade", "Probabilidade simples"),
        ]),
    ]),
    ("informatica", "Noções de Informática", "laptop", 6, 25, [
        ("sistemas", "Sistemas operacionais", [
            ("arquivos", "Arquivos e pastas"),
            ("atalhos", "Atalhos de teclado"),
        ]),
        ("escritorio", "Editores e planilhas", [
            ("editor-texto", "Editor de texto"),
            ("planilhas", "Planilhas: fórmulas e funções"),
        ]),
        ("internet", "Internet e segurança", [
            ("navegadores", "Navegadores e correio eletrônico"),
            ("seguranca", "Segurança da informação"),
        ]),
    ]),
    ("conhecimentos-especificos", "Conhecimentos Específicos", "landmark", 16, 30, [
        ("administracao", "Administração pública", [
            ("principios", "Princípios da administração pública"),
            ("organizacao", "Administração direta e indireta"),
        ]),
        ("atos", "Atos administrativos", [
            ("atributos", "Atributos e requisitos"),
            ("extincao", "Anulação e revogação"),
        ]),
        ("agentes", "Agentes públicos", [
            ("regime", "Regime jurídico e estágio probatório"),
            ("deveres", "Deveres e proibições"),
        ]),
        ("redacao", "Redação oficial", [
            ("manual", "Manual de Redação da Presidência"),
            ("comunicacoes", "Ofício e correio eletrônico oficial"),
        ]),
        ("arquivo", "Noções de arquivologia", [
            ("gestao-documentos", "Gestão de documentos"),
            ("temporalidade", "Tabela de temporalidade"),
        ]),
    ]),
]


def edital():
    return {
        "formato": "concurseiro-edital",
        "versao": 1,
        "edital": {
            "chave": "vila-aurora-2027",
            "orgao": "Prefeitura Municipal de Vila Aurora",
            "numero": "004/2027",
            "banca": "Instituto Avaliar",
            "publicado_em": "2027-02-01",
            "prova_em": "2027-05-16",
            "fonte": "vila-aurora-004-2027.pdf",
            "nota": "Concurso fictício, só para a apresentação do MentorIA.",
        },
        "cargo": {
            "chave": "assistente-administrativo",
            "nome": "Assistente Administrativo",
            "requisito": "Ensino médio completo.",
            "vagas": "4 + cadastro de reserva",
            "carga_horaria": "40h",
            "vencimento_centavos": 328000,
            "nota_minima_centesimos": 500,
        },
        "materias": [
            {
                "chave": m, "nome": nome, "icone": icone, "questoes": q, "valor_centesimos": v,
                "itens": [
                    {"chave": a, "nome": an, "itens": [{"chave": t, "nome": tn} for t, tn in topicos]}
                    for a, an, topicos in assuntos
                ],
            }
            for m, nome, icone, q, v, assuntos in MATERIAS
        ],
    }


# ---- Materiais ----------------------------------------------------------------------------------

PLANALTO = "https://www.planalto.gov.br/ccivil_03"
# (chave, item, tipo, título, link, duração, descrição)
MATERIAIS = [
    ("lp-apostila-crase", item("lingua-portuguesa", "sintaxe", "regencia-crase"), "pdf",
     "Regência e crase em 12 páginas", "https://example.org/apostilas/regencia-crase.pdf", "40:00",
     "Teoria curta com os casos que mais caem e 20 exercícios resolvidos."),
    ("lp-apostila-concordancia", item("lingua-portuguesa", "sintaxe", "concordancia"), "pdf",
     "Concordância sem decoreba", "https://example.org/apostilas/concordancia.pdf", "35:00",
     "Sujeito posposto, verbos impessoais e o pronome se."),
    ("lp-acordo-ortografico", item("lingua-portuguesa", "ortografia", "hifen"), "outro",
     "Guia do Acordo Ortográfico", "https://example.org/guias/acordo-ortografico.html", "25:00",
     "As regras do hífen e da acentuação depois do acordo."),
    ("rl-porcentagem", item("raciocinio-logico", "aritmetica", "porcentagem"), "pdf",
     "Porcentagem em situações reais", "https://example.org/apostilas/porcentagem.pdf", "30:00",
     "Aumentos e descontos sucessivos, com o fator multiplicativo."),
    ("rl-proposicoes", item("raciocinio-logico", "proposicoes", "conectivos"), "pdf",
     "Tabelas-verdade passo a passo", "https://example.org/apostilas/tabelas-verdade.pdf", "45:00",
     "Os cinco conectivos e como montar a tabela de uma proposição composta."),
    ("inf-planilhas", item("informatica", "escritorio", "planilhas"), "outro",
     "Funções de planilha mais cobradas", "https://example.org/guias/planilhas.html", "30:00",
     "SOMA, MÉDIA, SE, PROCV e referências absolutas."),
    ("inf-seguranca", item("informatica", "internet", "seguranca"), "pdf",
     "Cartilha de segurança na internet", "https://example.org/apostilas/seguranca.pdf", "35:00",
     "Senhas, golpes por e-mail, backup e cópias de segurança."),
    ("ce-constituicao", item("conhecimentos-especificos", "administracao", "principios"),
     "legislacao", "Constituição Federal, art. 37", f"{PLANALTO}/constituicao/constituicao.htm",
     "20:00", "Os princípios da administração pública e as regras do concurso público."),
    ("ce-lei-9784", item("conhecimentos-especificos", "atos", "extincao"), "legislacao",
     "Lei 9.784/1999 (processo administrativo)", f"{PLANALTO}/leis/l9784.htm", "30:00",
     "Arts. 53 a 55: anulação, revogação e convalidação."),
    ("ce-lei-8112", item("conhecimentos-especificos", "agentes", "deveres"), "legislacao",
     "Lei 8.112/1990, arts. 116 e 117", f"{PLANALTO}/leis/l8112cons.htm", "25:00",
     "Os deveres e as proibições do servidor."),
    ("ce-manual-redacao", item("conhecimentos-especificos", "redacao", "manual"), "outro",
     "Manual de Redação da Presidência",
     "https://www4.planalto.gov.br/centrodeestudos/assuntos/manual-de-redacao-da-presidencia-da-republica",
     "50:00", "Os capítulos de ofício e correio eletrônico."),
    ("ce-lei-8159", item("conhecimentos-especificos", "arquivo", "gestao-documentos"),
     "legislacao", "Lei 8.159/1991 (arquivos públicos)", f"{PLANALTO}/leis/l8159.htm", "15:00",
     "A gestão de documentos e os arquivos correntes, intermediários e permanentes."),
]


def materiais():
    return {
        "formato": "concurseiro-materiais",
        "versao": 1,
        "lote": {"chave": "materiais-vila-aurora", "autor": AUTOR,
                 "escrito_em": "2027-02-20 19:00:00",
                 "nota": "Materiais de exemplo do concurso fictício da apresentação."},
        "materiais": [
            {"chave": k, "item": i, "tipo": t, "titulo": ti, "link": l, "duracao": d, "descricao": de}
            for k, i, t, ti, l, d, de in MATERIAIS
        ],
    }


# ---- Notas ----------------------------------------------------------------------------------------

NOTAS = [
    ("lp-crase", "base", "Crase: quando usar", item("lingua-portuguesa", "sintaxe", "regencia-crase"),
     """A crase é a junção da preposição **a** com o artigo **a**. Ela só existe quando o termo
regente pede a preposição e o termo seguinte aceita o artigo.

## O teste da troca

Troque a palavra feminina por uma masculina. Se aparecer **ao**, há crase.

- Fui **à** prefeitura → Fui **ao** fórum.
- Conheço **a** prefeitura → Conheço **o** fórum (sem crase).

## Casos proibidos

| Antes de | Exemplo |
|---|---|
| verbo | Começou **a** estudar. |
| palavra masculina | Andou **a** cavalo. |
| pronome pessoal | Entreguei **a** ela. |
"""),
    ("rl-porcentagem", "resumo", "Porcentagem com o fator", item("raciocinio-logico", "aritmetica",
     "porcentagem"),
     """Use o **fator multiplicativo** em vez de calcular a parte e somar.

- Aumento de 20%: multiplique por **1,20**.
- Desconto de 15%: multiplique por **0,85**.

## Aumentos sucessivos

Multiplique os fatores. Dois aumentos de 10% dão $1{,}10 \\times 1{,}10 = 1{,}21$: um aumento de
**21%**, e não de 20%.
"""),
    ("inf-planilhas", "resumo", "Funções de planilha", item("informatica", "escritorio", "planilhas"),
     """| Função | O que faz | Exemplo |
|---|---|---|
| `SOMA` | soma um intervalo | `=SOMA(A1:A10)` |
| `MÉDIA` | média aritmética | `=MÉDIA(B2:B8)` |
| `SE` | escolhe por uma condição | `=SE(C2>=7;"Aprovado";"Revisar")` |
| `PROCV` | busca numa tabela | `=PROCV(E2;A2:C50;3;0)` |

> [!TIP]
> O `$` fixa a linha ou a coluna ao copiar a fórmula: `$A$1` não muda.
"""),
    ("ce-principios", "base", "Princípios da administração (LIMPE)", item("conhecimentos-especificos",
     "administracao", "principios"),
     """O art. 37 da Constituição lista cinco princípios expressos:

1. **Legalidade**: o administrador só faz o que a lei permite.
2. **Impessoalidade**: o ato busca o interesse público, sem favorecer ninguém.
3. **Moralidade**: além de legal, o ato precisa ser ético.
4. **Publicidade**: os atos são divulgados, salvo o sigilo previsto em lei.
5. **Eficiência**: o melhor resultado com o menor custo.
"""),
    ("ce-anulacao-revogacao", "comparacao", "Anulação ou revogação?", item("conhecimentos-especificos",
     "atos", "extincao"),
     """| | Anulação | Revogação |
|---|---|---|
| Motivo | ilegalidade | conveniência e oportunidade |
| Quem faz | a administração ou o Judiciário | só a administração |
| Efeitos | retroagem (*ex tunc*) | daqui para a frente (*ex nunc*) |
| Prazo | 5 anos, com efeito favorável e boa-fé | não há |

Base: Lei 9.784/1999, arts. 53 e 54, e Súmula 473 do STF.
"""),
]


def notas():
    return {
        "formato": "concurseiro-notas",
        "versao": 1,
        "lote": {"chave": "notas-vila-aurora", "autor": AUTOR, "escrito_em": "2027-03-09 20:00:00",
                 "nota": "Notas de exemplo do concurso fictício da apresentação."},
        "notas": [
            {"chave": k, "tipo": t, "titulo": ti, "itens": [{"item": i, "principal": True}],
             "markdown": md}
            for k, t, ti, i, md in NOTAS
        ],
    }


# ---- Questões -------------------------------------------------------------------------------------

# (chave, tópico, enunciado, [(texto, explicação)] de A a E, gabarito, dificuldade)
QUESTOES = [
    ("lp-01", item("lingua-portuguesa", "sintaxe", "regencia-crase"),
     "Assinale a frase em que o acento indicativo de crase está correto.",
     [("Ele começou à estudar cedo.", "Não há crase antes de verbo."),
      ("Entreguei o relatório à diretora.", "Certa: entregar a + a diretora."),
      ("Fomos à pé até a prefeitura.", "Não há crase antes de palavra masculina."),
      ("O ofício foi enviado à todos.", "Não há crase antes de pronome indefinido."),
      ("Refiro-me à este caso.", "Não há crase antes de pronome demonstrativo masculino.")],
     "B", "facil"),
    ("lp-02", item("lingua-portuguesa", "sintaxe", "concordancia"),
     "Assinale a frase que segue a norma-padrão quanto à concordância verbal.",
     [("Fazem dois anos que o concurso saiu.", "Fazer indicando tempo é impessoal: faz."),
      ("Houveram muitas inscrições.", "Haver no sentido de existir é impessoal: houve."),
      ("Existem vagas para o cargo.", "Certa: existir concorda com vagas."),
      ("Precisam-se de servidores.", "Com preposição, o verbo fica no singular."),
      ("Devem haver mudanças no edital.", "O auxiliar de haver também fica no singular.")],
     "C", "media"),
    ("lp-03", item("lingua-portuguesa", "sintaxe", "pontuacao"),
     "Em qual frase a vírgula separa indevidamente o sujeito do verbo?",
     [("Os candidatos aprovados, serão convocados em maio.", "Certa: não se separa o sujeito do verbo."),
      ("Em maio, os aprovados serão convocados.", "Adjunto deslocado pode vir com vírgula."),
      ("Os aprovados, que fizeram a prova, serão convocados.", "Oração explicativa entre vírgulas."),
      ("Maria, a nova servidora, chegou cedo.", "Aposto entre vírgulas."),
      ("Chegaram os documentos, mas faltou o ofício.", "Vírgula antes de mas.")],
     "A", "facil"),
    ("lp-04", item("lingua-portuguesa", "ortografia", "acentuacao"),
     "Assinale a palavra acentuada corretamente.",
     [("Idéia", "Sem acento depois do Acordo."), ("Heróico", "Sem acento depois do Acordo."),
      ("Juíza", "Certa: i tônico em hiato."), ("Vôo", "Sem acento depois do Acordo."),
      ("Pára (verbo)", "Sem acento depois do Acordo.")],
     "C", "media"),
    ("rl-01", item("raciocinio-logico", "aritmetica", "porcentagem"),
     "Um produto de R$ 200,00 teve dois aumentos seguidos de 10%. Qual o preço final?",
     [("R$ 220,00", "Só o primeiro aumento."), ("R$ 240,00", "Somou 20% sobre o preço inicial."),
      ("R$ 242,00", "Certa: 200 × 1,1 × 1,1 = 242."), ("R$ 244,00", "Conta errada."),
      ("R$ 250,00", "Conta errada.")],
     "C", "media"),
    ("rl-02", item("raciocinio-logico", "proposicoes", "equivalencias"),
     "A negação de \"Todos os servidores são pontuais\" é:",
     [("Nenhum servidor é pontual.", "Isso é a contrária, não a negação."),
      ("Algum servidor não é pontual.", "Certa: a negação de todo é algum não."),
      ("Todos os servidores não são pontuais.", "Equivale a nenhum."),
      ("Algum servidor é pontual.", "Não nega a frase."),
      ("Nenhum servidor é impontual.", "Não nega a frase.")],
     "B", "media"),
    ("rl-03", item("raciocinio-logico", "aritmetica", "proporcao"),
     "Três servidores digitalizam 600 páginas em 4 horas. Em quantas horas cinco servidores "
     "digitalizam as mesmas páginas, no mesmo ritmo?",
     [("2 horas", "Conta errada."), ("2,4 horas", "Certa: 3 × 4 = 12; 12 ÷ 5 = 2,4."),
      ("3 horas", "Conta errada."), ("6,6 horas", "Tratou como direta."),
      ("7 horas", "Conta errada.")],
     "B", "media"),
    ("rl-04", item("raciocinio-logico", "contagem", "probabilidade"),
     "Num dado comum, qual a probabilidade de sair um número par?",
     [("1/6", "Só um dos pares."), ("1/3", "Dois de seis."), ("1/2", "Certa: 3 de 6."),
      ("2/3", "Quatro de seis."), ("5/6", "Cinco de seis.")],
     "C", "facil"),
    ("inf-01", item("informatica", "escritorio", "planilhas"),
     "Numa planilha, a fórmula `=SOMA(A1:A3)`, com A1 = 2, A2 = 5 e A3 = 3, resulta em:",
     [("3", "É o valor de A3."), ("5", "É o valor de A2."), ("8", "Soma só A2 e A3."),
      ("10", "Certa: 2 + 5 + 3."), ("30", "Multiplicou os valores.")],
     "D", "facil"),
    ("inf-02", item("informatica", "internet", "seguranca"),
     "Um e-mail pede que você confirme a senha do banco num link. Isso é um exemplo de:",
     [("Backup", "Backup é cópia de segurança."), ("Phishing", "Certa: golpe para roubar dados."),
      ("Firewall", "Firewall filtra o tráfego."), ("Criptografia", "Protege dados."),
      ("Antivírus", "Programa de proteção.")],
     "B", "facil"),
    ("inf-03", item("informatica", "escritorio", "planilhas"),
     "Ao copiar a fórmula `=A1+$B$1` de C1 para C2, ela passa a ser:",
     [("=A1+$B$1", "A1 é relativa e muda."), ("=A2+$B$2", "$B$1 é absoluta e não muda."),
      ("=A2+$B$1", "Certa: só a referência relativa muda."), ("=B2+$B$1", "A coluna não muda."),
      ("=A2+B1", "O $ continua na fórmula.")],
     "C", "media"),
    ("inf-04", item("informatica", "internet", "seguranca"),
     "Qual é a prática mais segura para guardar cópias de arquivos importantes?",
     [("Manter só no computador de uso diário.", "Uma falha perde tudo."),
      ("Enviar por e-mail para si mesmo.", "Não é uma rotina de backup."),
      ("Fazer backup periódico em outro local.", "Certa: a cópia fica longe do original."),
      ("Compartilhar a pasta com os colegas.", "Expõe os arquivos."),
      ("Renomear os arquivos com a data.", "Não cria cópia nenhuma.")],
     "C", "facil"),
    ("ce-01", item("conhecimentos-especificos", "administracao", "principios"),
     "O princípio que obriga o administrador a agir só quando a lei permite é o da:",
     [("Eficiência", "Trata do resultado."), ("Publicidade", "Trata da divulgação."),
      ("Legalidade", "Certa."), ("Moralidade", "Trata da ética."),
      ("Impessoalidade", "Trata do interesse público.")],
     "C", "facil"),
    ("ce-02", item("conhecimentos-especificos", "atos", "extincao"),
     "A retirada de um ato legal por não ser mais conveniente se chama:",
     [("Anulação", "A anulação é por ilegalidade."), ("Revogação", "Certa."),
      ("Cassação", "Cassação é por descumprimento do beneficiário."),
      ("Convalidação", "Convalidar corrige o vício."), ("Caducidade", "Caducidade vem de lei nova.")],
     "B", "media"),
    ("ce-03", item("conhecimentos-especificos", "atos", "atributos"),
     "O atributo que permite à administração executar o ato sem ordem judicial é a:",
     [("Presunção de legitimidade", "Presume o ato legal."), ("Imperatividade", "Impõe obrigação."),
      ("Autoexecutoriedade", "Certa."), ("Tipicidade", "O ato corresponde a uma figura legal."),
      ("Motivação", "É a exposição dos motivos.")],
     "C", "media"),
    ("ce-04", item("conhecimentos-especificos", "redacao", "comunicacoes"),
     "Segundo o Manual de Redação da Presidência, o fecho para autoridades de mesma hierarquia é:",
     [("Respeitosamente", "É para autoridades superiores."), ("Atenciosamente", "Certa."),
      ("Cordialmente", "Não está no Manual."), ("Saudações", "Não está no Manual."),
      ("Abraços", "Não é formal.")],
     "B", "facil"),
    ("ce-05", item("conhecimentos-especificos", "arquivo", "gestao-documentos"),
     "Os documentos ainda em uso frequente pelo setor que os produziu ficam no arquivo:",
     [("Permanente", "Guarda o que tem valor histórico."), ("Intermediário", "Uso eventual."),
      ("Corrente", "Certa: uso frequente, junto de quem produziu."),
      ("Central", "Não é uma das três idades."), ("Morto", "Termo informal, não técnico.")],
     "C", "facil"),
    ("ce-06", item("conhecimentos-especificos", "arquivo", "temporalidade"),
     "O instrumento que define por quanto tempo cada documento é guardado e qual o destino dele é:",
     [("Plano de classificação", "Organiza por função, não por prazo."),
      ("Tabela de temporalidade", "Certa: prazos de guarda e destinação."),
      ("Inventário", "Descreve o acervo."), ("Protocolo", "Registra a entrada e a saída."),
      ("Arquivo permanente", "É uma fase, não um instrumento.")],
     "B", "media"),
]

BATERIAS = [
    ("bateria-lp", "Português: crase, concordância e pontuação", ["lp-01", "lp-02", "lp-03", "lp-04"]),
    ("bateria-rl", "Raciocínio: porcentagem, lógica e proporção", ["rl-01", "rl-02", "rl-03", "rl-04"]),
    ("bateria-inf", "Informática: planilhas e segurança", ["inf-01", "inf-02", "inf-03", "inf-04"]),
    ("bateria-ce", "Princípios e atos administrativos", ["ce-01", "ce-02", "ce-03", "ce-04"]),
    ("bateria-ce-arquivo", "Arquivologia: idades e temporalidade", ["ce-05", "ce-06"]),
]
TODAS = [q[0] for q in QUESTOES][:16]  # os simulados: as 16 primeiras


# ---- O treino antes do plano --------------------------------------------------------------------
# O passeio mostra a Evolução de quem já estuda há um mês: a linha do acerto de cada matéria só
# aparece com 8 primeiras tentativas na semana. As questões desse treino saem de glossários (a
# definição e o nome, nos dois sentidos) e de contas (o raciocínio lógico), com as alternativas
# sorteadas de forma fixa (a semente), e ficam no acervo como as outras.

SORTE = random.Random(2027)

CONECTIVOS = [  # (conectivo, a relação, uma frase com ele)
    ("embora", "concessão", "Embora chovesse, o candidato chegou cedo."),
    ("porém", "oposição", "Ela estudou o mês inteiro, porém não revisou a matéria."),
    ("porque", "causa", "Ele faltou à prova porque estava doente."),
    ("portanto", "conclusão", "Leu o edital inteiro; portanto, conhece as regras."),
    ("caso", "condição", "Caso chova, a prova será mantida."),
    ("conforme", "conformidade", "Preencha o cartão conforme as instruções."),
    ("à medida que", "proporção", "À medida que estudava, ganhava confiança."),
    ("para que", "finalidade", "Saiu cedo para que não perdesse a prova."),
    ("assim como", "comparação", "Ele, assim como a irmã, passou no concurso."),
    ("quando", "tempo", "Quando o edital saiu, ela já estudava."),
]

GRAFIAS = [  # (a forma certa, a errada mais comum)
    ("exceção", "excessão"), ("privilégio", "previlégio"), ("beneficente", "beneficiente"),
    ("paralisar", "paralizar"), ("ascensão", "acensão"), ("cônjuge", "cônjugue"),
    ("reivindicar", "reinvindicar"), ("empecilho", "impecilho"), ("frustrado", "frustado"),
    ("advogado", "adevogado"), ("prazeroso", "prazeiroso"), ("muçarela", "mussarela"),
]

# (matéria, tópico, [(termo, definição)]): o glossário de cada tópico.
GLOSSARIOS = [
    ("informatica", ("internet", "seguranca"), [
        ("Phishing", "golpe que imita uma instituição para roubar senhas e dados"),
        ("Ransomware", "programa que sequestra os arquivos e pede resgate para liberá-los"),
        ("Spyware", "programa que espiona o uso do computador e envia os dados a terceiros"),
        ("Firewall", "filtro que controla o tráfego que entra e sai da rede"),
        ("Backup", "cópia de segurança dos arquivos, guardada em outro lugar"),
        ("Worm", "praga que se espalha sozinha pela rede, sem precisar de outro programa"),
        ("Cavalo de Troia", "programa que parece útil, mas abre caminho para um invasor"),
        ("Autenticação em dois fatores",
         "acesso que pede, além da senha, um código gerado em outro dispositivo"),
    ]),
    ("informatica", ("internet", "navegadores"), [
        ("CCO", "campo do e-mail cujos destinatários ficam ocultos para os demais"),
        ("Spam", "mensagem enviada em massa sem que o destinatário tenha pedido"),
        ("Cookie", "pequeno arquivo que o site guarda no navegador para lembrar o visitante"),
        ("HTTPS", "protocolo que cifra a comunicação entre o navegador e o site"),
        ("Cache", "cópia local de páginas e imagens, para elas carregarem mais rápido"),
        ("Navegação anônima", "modo que não guarda o histórico nem os cookies ao fechar"),
        ("URL", "endereço de uma página ou de um arquivo na internet"),
        ("Download", "transferência de um arquivo da internet para o computador"),
    ]),
    ("conhecimentos-especificos", ("administracao", "principios"), [
        ("Legalidade", "a administração só pode fazer o que a lei permite"),
        ("Impessoalidade", "o ato visa o interesse público, sem favorecer nem perseguir ninguém"),
        ("Moralidade", "a conduta segue a ética e a boa-fé, além da letra da lei"),
        ("Publicidade", "os atos são divulgados para que todos possam acompanhá-los"),
        ("Eficiência", "o serviço busca o melhor resultado com o menor custo"),
    ]),
    ("conhecimentos-especificos", ("atos", "extincao"), [
        ("Anulação", "retirada do ato ilegal, com efeitos desde a origem"),
        ("Revogação", "retirada do ato legal que deixou de ser conveniente ou oportuno"),
        ("Cassação", "retirada porque o beneficiário descumpriu as condições do ato"),
        ("Caducidade", "retirada porque uma lei nova tornou o ato incompatível"),
        ("Convalidação", "correção de um vício sanável, que mantém o ato"),
    ]),
    ("conhecimentos-especificos", ("atos", "atributos"), [
        ("Presunção de legitimidade", "o ato é tido como legal e verdadeiro até prova em contrário"),
        ("Imperatividade", "o ato impõe obrigações a terceiros, mesmo sem a concordância deles"),
        ("Autoexecutoriedade", "a administração executa o ato sem precisar de ordem judicial"),
        ("Tipicidade", "o ato corresponde a uma figura prevista em lei"),
    ]),
    ("conhecimentos-especificos", ("arquivo", "gestao-documentos"), [
        ("Arquivo corrente", "documentos em uso frequente, junto de quem os produziu"),
        ("Arquivo intermediário", "documentos de uso eventual, que aguardam a destinação"),
        ("Arquivo permanente", "documentos guardados para sempre pelo valor histórico ou de prova"),
        ("Protocolo", "registro do recebimento, da tramitação e da expedição dos documentos"),
        ("Eliminação", "destruição dos documentos sem valor, depois do prazo de guarda"),
    ]),
]


def _alternativas(certa, outras):
    """As cinco alternativas (texto, explicação), a certa num lugar sorteado; devolve (lista, letra)."""
    lista = SORTE.sample(outras, 4)
    lugar = SORTE.randrange(5)
    lista.insert(lugar, certa)
    return lista, "ABCDE"[lugar]


def _treino_lp():
    questoes = []
    relacao = {c: r for c, r, _ in CONECTIVOS}
    for n, (c, r, frase) in enumerate(CONECTIVOS):
        outras = [(o, f"\"{a}\" é que expressaria {o}.") for a, o, _ in CONECTIVOS if a != c]
        alts, gab = _alternativas((r, f"Certa: \"{c}\" introduz uma ideia de {r}."), outras)
        questoes.append((f"lp-t{2 * n + 1:02d}", item("lingua-portuguesa", "interpretacao", "coesao"),
                         f"Na frase \"{frase}\", o conectivo \"{c}\" expressa ideia de:", alts, gab,
                         "facil"))
        outras = [(a, f"\"{a}\" expressa {relacao[a]}.") for a, _, _ in CONECTIVOS if a != c]
        alts, gab = _alternativas((c, f"Certa: \"{c}\" expressa {r}."), outras)
        questoes.append((f"lp-t{2 * n + 2:02d}", item("lingua-portuguesa", "interpretacao", "coesao"),
                         f"Assinale o conectivo que expressa {r}.", alts, gab, "media"))
    for n, (certa, errada) in enumerate(GRAFIAS):
        outras = [(e, f"O certo é \"{c}\".") for c, e in GRAFIAS if c != certa]
        alts, gab = _alternativas((certa, "Certa."), outras)
        questoes.append((f"lp-g{n + 1:02d}", item("lingua-portuguesa", "ortografia", "grafia"),
                         "Assinale a palavra escrita de acordo com a norma-padrão.", alts, gab,
                         "facil"))
    return questoes


def _reais(valor):
    inteiro, centavos = divmod(round(valor * 100), 100)
    return f"R$ {inteiro:,}".replace(",", ".") + f",{centavos:02d}"


def _treino_rl():
    questoes = []
    for n in range(34):
        tipo = n % 5
        if tipo == 0:  # a parte de um valor
            p = SORTE.choice([5, 12, 15, 20, 25, 30, 40])
            v = SORTE.choice([120, 160, 240, 300, 360, 480, 600])
            certa = v * p / 100
            erradas = [(v * p / 10, "Errou a casa decimal."), (v * (100 - p) / 100, "É o restante."),
                       (v * (p + 5) / 100, f"Usou {p + 5}%."), (v * p / 1000, "Errou a casa decimal.")]
            enunciado = f"Quanto é {p}% de {_reais(v)}?"
            conta = f"{v} × {p} ÷ 100 = {_reais(certa)}"
            topico = ("aritmetica", "porcentagem")
            fmt = _reais
        elif tipo == 1:  # o desconto
            p = SORTE.choice([10, 15, 20, 25, 30])
            v = SORTE.choice([80, 120, 200, 250, 320, 400])
            certa = v * (100 - p) / 100
            erradas = [(v * p / 100, "É o valor do desconto."), (v * (100 + p) / 100, "Somou em vez de tirar."),
                       (v - p, "Tirou o número, não a porcentagem."), (v * (100 - p - 5) / 100, "Conta errada.")]
            enunciado = f"Um produto de {_reais(v)} teve desconto de {p}%. Qual o preço final?"
            conta = f"{v} × {(100 - p) / 100:.2f}".replace(".", ",") + f" = {_reais(certa)}"
            topico = ("aritmetica", "porcentagem")
            fmt = _reais
        elif tipo == 2:  # a regra de três inversa
            a, b = SORTE.choice([(2, 4), (3, 6), (4, 8), (6, 4), (6, 9), (5, 10), (4, 6)])
            h = SORTE.choice([6, 12, 18, 24])
            certa = a * h / b
            erradas = [(b * h / a, "Tratou como direta."), (h + a - b, "Conta errada."),
                       (a * h, "Esqueceu de dividir."), (certa + 2, "Conta errada.")]
            enunciado = (f"{a} servidores fazem uma tarefa em {h} horas. No mesmo ritmo, em quantas "
                         f"horas {b} servidores fazem a mesma tarefa?")
            conta = f"{a} × {h} = {a * h}; {a * h} ÷ {b} = {certa:g}"
            topico = ("aritmetica", "proporcao")
            fmt = lambda x: f"{x:g} horas".replace(".", ",")
        elif tipo == 3:  # a contagem
            c, d = SORTE.choice([(3, 4), (4, 5), (5, 3), (6, 2), (3, 7), (4, 4)])
            certa = c * d
            erradas = [(c + d, "Somou em vez de multiplicar."), (c * d + c, "Conta errada."),
                       (2 * c * d, "Contou cada par duas vezes."), (c * d - 1, "Conta errada.")]
            enunciado = (f"Uma pessoa tem {c} camisas e {d} calças. De quantas formas diferentes ela "
                         f"pode se vestir com uma camisa e uma calça?")
            conta = f"{c} × {d} = {certa}"
            topico = ("contagem", "principio-contagem")
            fmt = lambda x: f"{x:g}"
        else:  # a probabilidade
            r, z = SORTE.choice([(3, 5), (2, 6), (4, 4), (5, 3), (1, 7), (3, 9)])
            from fractions import Fraction
            certa = Fraction(r, r + z)
            erradas = [(Fraction(z, r + z), "É a chance da outra cor."), (Fraction(r, z) if r != z else Fraction(1, r + z + 1), "Dividiu pelas outras, não pelo total."),
                       (Fraction(1, r + z), "É a chance de uma bola só."), (Fraction(r, r + z + 2), "Conta errada.")]
            enunciado = (f"Uma urna tem {r} bolas vermelhas e {z} azuis. Sorteando uma, qual a "
                         f"probabilidade de ela ser vermelha?")
            conta = f"{r} de {r + z}"
            topico = ("contagem", "probabilidade")
            fmt = lambda x: f"{x.numerator}/{x.denominator}" if x.denominator != 1 else f"{x.numerator}"
        vistos = {fmt(certa)}
        outras = []
        for valor, porque in erradas:
            texto = fmt(valor)
            if texto not in vistos:
                vistos.add(texto)
                outras.append((texto, porque))
        extra = 1
        while len(outras) < 4:  # as erradas que coincidiram: mais uma
            texto = fmt(certa * (1 + extra / 10) if not isinstance(certa, int) else certa + extra)
            extra += 1
            if texto not in vistos:
                vistos.add(texto)
                outras.append((texto, "Conta errada."))
        alts, gab = _alternativas((fmt(certa), f"Certa: {conta}."), outras)
        questoes.append((f"rl-t{n + 1:02d}", item("raciocinio-logico", *topico), enunciado, alts, gab,
                         "media" if tipo in (2, 4) else "facil"))
    return questoes


def _nome(termo):
    """O termo no meio da frase: a inicial minúscula, menos nas siglas ("HTTPS", "CCO")."""
    return termo if termo[1:2].isupper() else termo[0].lower() + termo[1:]


def _treino_glossario(materia, prefixo):
    questoes = []
    termos = [(t, d) for m, _, lista in GLOSSARIOS if m == materia for t, d in lista]
    for topico, lista in [(tp, l) for m, tp, l in GLOSSARIOS if m == materia]:
        for t, d in lista:
            # As erradas do mesmo tópico primeiro; o que faltar, da matéria.
            vizinhos = [x for x in lista if x[0] != t]
            longe = [x for x in termos if x[0] != t and x not in vizinhos]
            outros = vizinhos + SORTE.sample(longe, max(0, 4 - len(vizinhos)))
            n = len(questoes)
            alts, gab = _alternativas((t, f"Certa: é a definição de {_nome(t)}."),
                                      [(o, f"{o}: {od}.") for o, od in outros])
            questoes.append((f"{prefixo}-t{n + 1:02d}", item(materia, *topico),
                             f"Assinale o nome do conceito: {d}.", alts, gab, "facil"))
            alts, gab = _alternativas((d[0].upper() + d[1:] + ".", f"Certa: é o conceito de {_nome(t)}."),
                                      [(od[0].upper() + od[1:] + ".", f"Esse é o conceito de {_nome(o)}.")
                                       for o, od in outros])
            questoes.append((f"{prefixo}-t{n + 2:02d}", item(materia, *topico),
                             f"Assinale o que define {_nome(t)}.", alts, gab, "media"))
    return questoes


TREINO = {
    "lingua-portuguesa": _treino_lp(),
    "raciocinio-logico": _treino_rl(),
    "informatica": _treino_glossario("informatica", "inf"),
    "conhecimentos-especificos": _treino_glossario("conhecimentos-especificos", "ce"),
}
NOMES = {m: nome for m, nome, *_ in MATERIAS}
SEMANAS = [date(2027, 2, 22), date(2027, 3, 1), date(2027, 3, 8)]  # as segundas
# Quantas questões novas cada matéria tem em cada semana (na de 08/03, a soma com as baterias do
# plano passa de 8) e o acerto (sobe de semana a semana; o raciocínio, mais devagar).
POR_SEMANA = [
    {"lingua-portuguesa": 9, "raciocinio-logico": 9, "informatica": 9, "conhecimentos-especificos": 9},
    {"lingua-portuguesa": 9, "raciocinio-logico": 9, "informatica": 9, "conhecimentos-especificos": 9},
    {"lingua-portuguesa": 5, "raciocinio-logico": 9, "informatica": 9, "conhecimentos-especificos": 5},
]
ACERTO = {"lingua-portuguesa": (0.55, 0.65, 0.80), "raciocinio-logico": (0.45, 0.55, 0.65),
          "informatica": (0.65, 0.75, 0.85), "conhecimentos-especificos": (0.55, 0.70, 0.80)}
DIAGNOSTICO = date(2027, 2, 28)  # o simulado diagnóstico, no fim da primeira semana


def _distribuir():
    """As baterias de treino: (chave, título, dia, matéria, [questões]); e o simulado diagnóstico."""
    resto = {m: [q[0] for q in qs] for m, qs in TREINO.items()}
    baterias = []
    for w, inicio in enumerate(SEMANAS):
        for k, (materia, n) in enumerate(POR_SEMANA[w].items()):
            chaves, resto[materia] = resto[materia][:n], resto[materia][n:]
            dia = inicio + timedelta(days=k + (1 if w == 2 else 0))
            baterias.append((f"treino-{materia}-{inicio.strftime('%d%m')}",
                             f"Treino de {NOMES[materia]}", dia, materia, chaves))
    diagnostico = [c for m in TREINO for c in resto[m][:4]]
    return baterias, diagnostico


TREINO_BATERIAS, DIAGNOSTICO_QUESTOES = _distribuir()


def questoes():
    return {
        "formato": "concurseiro-questoes",
        "versao": 1,
        "lote": {"chave": "questoes-vila-aurora", "autor": AUTOR, "escrito_em": "2027-02-20 19:30:00",
                 "nota": "Questões de exemplo do concurso fictício da apresentação."},
        "questoes": [
            {
                "chave": k, "formato": "multipla", "enunciado": enunciado,
                "alternativas": [{"letra": "ABCDE"[i], "texto": t, "explicacao": e}
                                 for i, (t, e) in enumerate(alts)],
                "gabarito": gab,
                "explicacao": next(e for i, (t, e) in enumerate(alts) if "ABCDE"[i] == gab),
                "dificuldade": dif, "origem": "gerada", "estado": "validada",
                "validacao": "Conferida pelo autor do exemplo.", "validada_em": "2027-02-20",
                "itens": [topico],
            }
            for k, topico, enunciado, alts, gab, dif in QUESTOES + [q for qs in TREINO.values() for q in qs]
        ],
        "baterias": [{"chave": k, "titulo": t, "objetivo": "Fixar os tópicos da semana.", "questoes": q}
                     for k, t, q in BATERIAS] +
                    [{"chave": k, "titulo": t, "objetivo": "Treinar os tópicos já estudados.",
                      "questoes": q} for k, t, _, _, q in TREINO_BATERIAS],
        "simulados": [
            {"chave": "simulado-diagnostico", "titulo": "Simulado diagnóstico",
             "prevista_em": DIAGNOSTICO.isoformat(), "duracao_min": 60,
             "questoes": DIAGNOSTICO_QUESTOES},
            {"chave": "simulado-1", "titulo": "Simulado 1", "prevista_em": "2027-03-14",
             "duracao_min": 60, "questoes": TODAS},
            {"chave": "simulado-2", "titulo": "Simulado 2", "prevista_em": "2027-03-21",
             "duracao_min": 60, "questoes": TODAS},
        ],
    }


# ---- Discursivas ----------------------------------------------------------------------------------

DISC_RESPOSTA = (
    "A anulação e a revogação retiram um ato administrativo do mundo jurídico, mas por motivos "
    "diferentes. A anulação acontece quando o ato é ilegal, e a revogação, quando ele é legal, mas "
    "deixou de ser conveniente ou oportuno para a Administração.\n"
    "Quanto à competência, a própria Administração pode anular os seus atos, e o Poder Judiciário "
    "também, quando provocado. Já a revogação é exclusiva da Administração, porque envolve um "
    "juízo de mérito que o juiz não pode substituir.\n"
    "Os efeitos também mudam: a anulação retroage, desfazendo o ato desde a origem, enquanto a "
    "revogação vale só para o futuro. Por isso, os efeitos já produzidos pelo ato revogado são "
    "mantidos.")


def discursivas():
    return {
        "formato": "concurseiro-discursivas",
        "versao": 1,
        "lote": {"chave": "discursivas-vila-aurora", "autor": AUTOR,
                 "escrito_em": "2027-02-20 19:40:00",
                 "nota": "Discursivas de exemplo do concurso fictício da apresentação."},
        "discursivas": [
            {"chave": "ce-curta-anulacao", "tipo": "curta", "titulo": "A retirada do ato ilegal",
             "enunciado": "Como se chama a retirada de um ato administrativo por ser ilegal?",
             "respostas": ["Anulação"],
             "padrao": "**Anulação.** Ela retira o ato ilegal, com efeitos desde a origem.",
             "dificuldade": "facil", "origem": "gerada", "estado": "validada",
             "validacao": "Conferida pelo autor do exemplo.", "validada_em": "2027-02-20",
             "itens": [item("conhecimentos-especificos", "atos", "extincao")]},
            {"chave": "ce-disc-anulacao-revogacao", "tipo": "discursiva",
             "titulo": "Anulação e revogação",
             "enunciado": "Diferencie a anulação da revogação dos atos administrativos. Em seu "
                          "texto, aborde:\n\n1. o motivo de cada uma;\n2. quem pode anular e "
                          "quem pode revogar;\n3. os efeitos de cada uma no tempo.",
             "padrao": "- **Motivo:** ilegalidade na anulação; conveniência e oportunidade na "
                       "revogação.\n- **Quem:** a Administração ou o Judiciário anulam; só a "
                       "Administração revoga.\n- **Efeitos:** a anulação retroage (ex tunc); a "
                       "revogação vale para o futuro (ex nunc).",
             "linhas_min": 8, "linhas_max": 15, "tempo_min": 25,
             "criterios": [
                 {"nome": "Motivo", "pontos": 3, "descricao": "Ilegalidade e conveniência."},
                 {"nome": "Competência", "pontos": 3, "descricao": "Quem anula e quem revoga."},
                 {"nome": "Efeitos", "pontos": 2, "descricao": "Ex tunc e ex nunc."},
                 {"nome": "Língua portuguesa", "pontos": 2,
                  "descricao": "Correção, coesão e registro formal."},
             ],
             "dificuldade": "media", "origem": "gerada", "estado": "validada",
             "validacao": "Conferida contra a Lei 9.784/1999, arts. 53 e 54.",
             "validada_em": "2027-02-20",
             "itens": [item("conhecimentos-especificos", "atos", "extincao")]},
        ],
    }


def correcoes():
    return {
        "formato": "concurseiro-correcoes",
        "versao": 1,
        "autor": AUTOR,
        "correcoes": [{
            "resposta": 2,
            "nota": 8.5,
            "nota_max": 10,
            "resumo": "Os três pontos pedidos estão certos e bem separados; faltou citar a base "
                      "legal e o prazo da anulação.",
            "criterios": [
                {"nome": "Motivo", "nota": 3, "max": 3,
                 "comentario": "Ilegalidade e conveniência, sem confusão."},
                {"nome": "Competência", "nota": 2.5, "max": 3,
                 "comentario": "Certo; caberia dizer que o Judiciário só anula quando provocado."},
                {"nome": "Efeitos", "nota": 1.5, "max": 2,
                 "comentario": "Certo, mas sem os termos ex tunc e ex nunc."},
                {"nome": "Língua portuguesa", "nota": 1.5, "max": 2,
                 "comentario": "Texto claro; uma repetição de \"ato\" no primeiro parágrafo."},
            ],
            "apontamentos": [
                {"numero": 1, "tipo": "acerto", "trecho": "A anulação acontece quando o ato é ilegal",
                 "categoria": "Conteúdo", "titulo": "O motivo da anulação, direto",
                 "comentario": "A frase separa os dois institutos pelo motivo, que é o centro da "
                               "questão."},
                {"numero": 2, "tipo": "sugestao",
                 "trecho": "a anulação retroage, desfazendo o ato desde a origem",
                 "categoria": "Conteúdo", "titulo": "Use o termo técnico",
                 "comentario": "A banca espera ex tunc aqui, e ex nunc na revogação."},
                {"numero": 3, "tipo": "atencao", "trecho": "Já a revogação é exclusiva da "
                                                           "Administração",
                 "categoria": "Fundamentação", "titulo": "Falta a base legal",
                 "comentario": "Cite a Lei 9.784/1999, art. 53, e a Súmula 473 do STF."},
            ],
            "documento": "## Visão geral\n\nResposta segura nos três pontos. Para chegar ao "
                         "10, cite a base legal e o prazo de cinco anos para anular atos com "
                         "efeitos favoráveis (Lei 9.784/1999, art. 54).",
        }],
    }


# ---- O plano --------------------------------------------------------------------------------------

def bloco(chave, tipo, titulo, minutos, topicos=(), materiais_=(), bateria=None, simulado=None,
          principal=False, discursivas=(), tarefas=(), partes=()):
    b = {"chave": chave, "tipo": tipo, "titulo": titulo, "minutos": minutos}
    if principal:
        b["principal"] = True
    if topicos:
        b["edital"] = list(topicos)
    if partes:  # o estudo em partes (migração 55): (tópico, parte, total)
        b["partes"] = [{"item": t, "parte": k, "de": n} for t, k, n in partes]
    if materiais_:
        b["materiais"] = list(materiais_)
    if bateria:
        b["bateria"] = bateria
    if simulado:
        b["simulado"] = simulado
    if discursivas:
        b["discursivas"] = list(discursivas)
    if tarefas:
        b["tarefas"] = list(tarefas)
    return b


def LP(*t): return item("lingua-portuguesa", *t)
def RL(*t): return item("raciocinio-logico", *t)
def INF(*t): return item("informatica", *t)
def CE(*t): return item("conhecimentos-especificos", *t)


DIAS = {
    date(2027, 3, 8): [
        bloco("ce-principios", "teoria", "Princípios da administração", 60,
              [CE("administracao", "principios")], ["ce-constituicao"], principal=True),
        bloco("lp-crase", "teoria", "Regência e crase", 50, [LP("sintaxe", "regencia-crase")],
              ["lp-apostila-crase"]),
    ],
    date(2027, 3, 9): [
        bloco("rl-porcentagem", "teoria", "Porcentagem", 50, [RL("aritmetica", "porcentagem")],
              ["rl-porcentagem"], principal=True),
        bloco("inf-planilhas", "teoria", "Funções de planilha", 45,
              [INF("escritorio", "planilhas")], ["inf-planilhas"]),
    ],
    date(2027, 3, 10): [
        bloco("ce-atos", "teoria", "Anulação e revogação", 60, [CE("atos", "extincao")],
              ["ce-lei-9784"], principal=True),
        bloco("lp-concordancia", "teoria", "Concordância", 50, [LP("sintaxe", "concordancia")],
              ["lp-apostila-concordancia"]),
    ],
    date(2027, 3, 11): [
        bloco("rl-logica", "teoria", "Conectivos e tabelas-verdade", 60,
              [RL("proposicoes", "conectivos")], ["rl-proposicoes"], principal=True),
        bloco("ce-questoes", "questoes", "Questões de administração", 40,
              [CE("administracao", "principios"), CE("atos", "extincao")], bateria="bateria-ce"),
    ],
    date(2027, 3, 12): [
        bloco("inf-seguranca", "teoria", "Segurança da informação", 45,
              [INF("internet", "seguranca")], principal=True),
        bloco("lp-questoes", "questoes", "Questões de português", 40,
              [LP("sintaxe", "regencia-crase"), LP("sintaxe", "concordancia")], bateria="bateria-lp"),
    ],
    date(2027, 3, 13): [
        bloco("revisao-semana", "revisao", "Revisão da semana", 60,
              [LP("sintaxe", "regencia-crase"), CE("administracao", "principios"),
               RL("aritmetica", "porcentagem")], principal=True),
    ],
    date(2027, 3, 14): [
        bloco("simulado-1", "simulado", "Simulado 1", 60, simulado="simulado-1", principal=True),
    ],
    date(2027, 3, 15): [
        bloco("ce-agentes", "teoria", "Deveres e proibições do servidor", 60,
              [CE("agentes", "deveres")], ["ce-lei-8112"], principal=True),
        bloco("rl-questoes", "questoes", "Questões de raciocínio", 40,
              [RL("aritmetica", "porcentagem"), RL("proposicoes", "equivalencias")],
              bateria="bateria-rl"),
        # A pontuação em duas partes (o estudo em partes, migração 55): a primeira na segunda; o
        # Edital do passeio mostra "Em progresso · 1/2" no cartão aberto.
        bloco("lp-pontuacao", "teoria", "Pontuação: a vírgula", 40, [LP("sintaxe", "pontuacao")],
              partes=[(LP("sintaxe", "pontuacao"), 1, 2)]),
    ],
    date(2027, 3, 16): [
        bloco("ce-redacao", "teoria", "Redação oficial", 60, [CE("redacao", "manual")],
              ["ce-manual-redacao"], principal=True),
        bloco("ce-discursiva", "discursiva", "Discursiva: anulação e revogação", 40,
              [CE("atos", "extincao")], discursivas=["ce-curta-anulacao",
                                                     "ce-disc-anulacao-revogacao"]),
    ],
    # Hoje: o bloco que o passeio abre tem os tópicos, dois materiais (um já estudado, na terça
    # passada) e a bateria pela metade.
    date(2027, 3, 17): [
        bloco("inf-planilhas-seguranca", "teoria", "Planilhas e segurança da informação", 60,
              [INF("escritorio", "planilhas"), INF("internet", "seguranca")],
              ["inf-planilhas", "inf-seguranca"], bateria="bateria-inf", principal=True,
              # Os objetivos (o do dono e o do agente), que contam na conclusão do bloco: o tutorial
              # do Cronograma os mostra.
              tarefas=[{"chave": "resumo-senhas",
                        "texto": "Escreva um resumo de cinco linhas sobre senhas fortes",
                        "icone": "pen-to-square"},
                       {"chave": "revisar-resumo", "texto": "Revisar o resumo com você",
                        "conclui": "agente"}]),
        bloco("ce-arquivo", "leitura", "Lei de arquivos públicos", 30,
              [CE("arquivo", "gestao-documentos")], ["ce-lei-8159"], bateria="bateria-ce-arquivo"),
        bloco("revisao-crase", "revisao", "Revisão de crase e concordância", 30,
              [LP("sintaxe", "regencia-crase"), LP("sintaxe", "concordancia")]),
    ],
    date(2027, 3, 18): [
        bloco("ce-atributos", "teoria", "Atributos do ato administrativo", 60,
              [CE("atos", "atributos")], principal=True),
        bloco("rl-proporcao", "teoria", "Razão e proporção", 50, [RL("aritmetica", "proporcao")]),
    ],
    date(2027, 3, 19): [
        bloco("lp-interpretacao", "teoria", "Interpretação de textos", 60,
              [LP("interpretacao", "compreensao")], principal=True),
        bloco("inf-atalhos", "teoria", "Atalhos de teclado", 30, [INF("sistemas", "atalhos")]),
    ],
    date(2027, 3, 20): [
        bloco("ce-temporalidade", "teoria", "Tabela de temporalidade", 45,
              [CE("arquivo", "temporalidade")], principal=True),
        bloco("revisao-sabado", "revisao", "Revisão de raciocínio", 40,
              [RL("aritmetica", "porcentagem"), RL("proposicoes", "conectivos")]),
    ],
    date(2027, 3, 21): [
        bloco("simulado-2", "simulado", "Simulado 2", 60, simulado="simulado-2", principal=True),
    ],
}


def plano():
    return {
        "formato": "concurseiro-cronograma",
        "versao": 1,
        "plano": {"chave": "plano-vila-aurora", "autor": AUTOR, "escrito_em": "2027-03-07 20:00:00",
                  "nota": "Duas semanas de exemplo, com o peso de cada matéria na prova."},
        "dias": [{"data": d.isoformat(), "blocos": b} for d, b in sorted(DIAS.items())],
    }


# ---- Observações da Evolução --------------------------------------------------------------------

def observacoes():
    return {
        "formato": "concurseiro-observacoes",
        "versao": 1,
        "etapa": "teoria",
        # O plano de etapas até a prova (16/05), que a trilha da Evolução mostra com os dias.
        "etapas": [
            {"etapa": "teoria", "inicio": "2027-03-08", "fim": "2027-04-11"},
            {"etapa": "revisao", "inicio": "2027-04-12", "fim": "2027-04-25"},
            {"etapa": "simulados", "inicio": "2027-04-26", "fim": "2027-05-08"},
            {"etapa": "reta-final", "inicio": "2027-05-09", "fim": "2027-05-15"},
        ],
        "lote": {"chave": "observacoes-vila-aurora", "autor": AUTOR,
                 "escrito_em": "2027-03-16 21:00:00"},
        "observacoes": [
            {"chave": "obs-situacao", "tipo": "situacao", "data": "2027-03-16",
             "texto": "Primeira semana completa: **15 de 15 blocos** feitos e o Simulado 1 "
                      "entregue com **12 de 16**.",
             "base": "15 blocos, 12 respostas de bateria e 1 simulado"},
            {"chave": "obs-avanco", "tipo": "avanco", "data": "2027-03-16",
             "texto": "Português foi de **2 de 4** na bateria para **3 de 4** no simulado.",
             "base": "8 respostas de Língua Portuguesa"},
            {"chave": "obs-atencao", "tipo": "atencao", "data": "2027-03-16",
             "texto": "Atos administrativos: **1 de 2** certas na revogação; vale rever a diferença "
                      "para a anulação.",
             "base": "2 respostas sobre a extinção dos atos"},
            {"chave": "obs-recomendacao", "tipo": "recomendacao", "data": "2027-03-16",
             "texto": "Quarta: planilhas e segurança com a bateria de informática, e uma revisão "
                      "curta de crase no fim do dia.",
             "base": "o plano da semana de 15/03",
             "acao": "Bateria de informática e revisão de crase", "dia": "2027-03-17"},
        ],
    }


# ---- O progresso ----------------------------------------------------------------------------------

def roteiro(pasta: Path) -> str:
    linhas = [
        f"edital|{pasta / 'edital.json'}",
        f"crono|{pasta / 'materiais.json'}|2027-02-20 19:00:00",
        f"crono|{pasta / 'questoes.json'}|2027-02-20 19:30:00",
        f"crono|{pasta / 'discursivas.json'}|2027-02-20 19:40:00",
        f"crono|{pasta / 'plano.json'}|2027-03-07 20:00:00",
        f"crono|{pasta / 'notas.json'}|2027-03-09 20:00:00",
    ]
    # O mês de treino antes do plano (e na primeira semana dele): as baterias de treino, com o
    # acerto subindo, e o simulado diagnóstico.
    gabarito = {q[0]: q[4] for qs in TREINO.values() for q in qs}
    for chave, _, dia, materia, questoes_ in TREINO_BATERIAS:
        w = next(i for i, inicio in enumerate(SEMANAS) if inicio <= dia < inicio + timedelta(days=7))
        certas = round(len(questoes_) * ACERTO[materia][w])
        erradas = {round((i + 0.5) * len(questoes_) / max(1, len(questoes_) - certas))
                   for i in range(len(questoes_) - certas)}
        for k, q in enumerate(questoes_):
            certa = gabarito[q]
            r = certa if k not in erradas else "ABCDE"[("ABCDE".index(certa) + 1 + k % 3) % 5]
            linhas.append(f"responder|{q}|{r}|{70 + 11 * (k % 7)}|{chave}|{dia.isoformat()} "
                          f"{19 if dia.weekday() < 5 else 9:02d}:{10 + 4 * k:02d}:00")
    respostas_diag = ",".join(gabarito[q] if k % 7 not in (1, 4, 6) else
                              "ABCDE"[("ABCDE".index(gabarito[q]) + 2) % 5]
                              for k, q in enumerate(DIAGNOSTICO_QUESTOES))
    linhas.append(f"sim|simulado-diagnostico|{DIAGNOSTICO.isoformat()} 09:00:00|"
                  f"{DIAGNOSTICO.isoformat()} 09:58:00|{respostas_diag}")
    # As respostas das baterias: (questão, resposta), algumas erradas, como de verdade.
    respostas = {
        "bateria-ce": [("ce-01", "C"), ("ce-02", "A"), ("ce-03", "C"), ("ce-04", "B")],
        "bateria-lp": [("lp-01", "B"), ("lp-02", "B"), ("lp-03", "A"), ("lp-04", "D")],
        "bateria-rl": [("rl-01", "C"), ("rl-02", "B"), ("rl-03", "D"), ("rl-04", "C")],
    }
    for dia, blocos in sorted(DIAS.items()):
        if dia >= HOJE:
            break
        for n, b in enumerate(blocos):
            instante = f"{dia.isoformat()} {8 + 2 * n:02d}:"
            # O agente dá por estudado o tópico inteiro ou a parte que o bloco estudou.
            partes = {p["item"]: p for p in b.get("partes", [])}
            for t in b.get("edital", []):
                if t in partes:
                    linhas.append(f"parte|{dia.isoformat()}|{t}|{partes[t]['parte']}|"
                                  f"{partes[t]['de']}")
                else:
                    linhas.append(f"marcar|{dia.isoformat()}|{t}")
            for m in b.get("materiais", []):
                linhas.append(f"estudar|{m}|{instante}40:00")
            for k, (q, r) in enumerate(respostas.get(b.get("bateria"), [])):
                linhas.append(f"responder|{q}|{r}|{90 + 15 * k}|{b['bateria']}|{instante}{45 + k:02d}:00")
            # Com itens (materiais, bateria, simulado), o bloco conclui sozinho quando eles
            # terminam; sem nenhum, o dono conclui.
            # (a revisão conclui com as notas revisadas, mais abaixo.)
            if (not b.get("materiais") and not b.get("bateria") and not b.get("simulado")
                    and not b.get("discursivas") and b["tipo"] != "revisao"):
                linhas.append(f"concluir|{dia.isoformat()}|{b['chave']}|{instante}59:00")
    # As discursivas da terça: a curta, certa, e a dissertativa, corrigida pelo agente à noite.
    linhas.append("escrever|ce-curta-anulacao|20|2027-03-16 10:20:00|Anulação")
    texto = DISC_RESPOSTA.replace("\n", "\\n")  # o roteiro escreve a quebra de linha como \n
    linhas.append(f"escrever|ce-disc-anulacao-revogacao|1380|2027-03-16 10:50:00|{texto}")
    linhas.append(f"crono|{pasta / 'correcoes.json'}|2027-03-16 20:30:00")
    # O Simulado 1, no domingo: 12 de 16 certas.
    gabarito = {q[0]: q[4] for q in QUESTOES}
    erradas = {"lp-02": "B", "lp-04": "D", "rl-03": "D", "ce-02": "A"}
    respostas_sim = ",".join(erradas.get(q, gabarito[q]) for q in TODAS)
    linhas.append(f"sim|simulado-1|2027-03-14 09:00:00|2027-03-14 09:52:00|{respostas_sim}")
    # Hoje: metade da bateria de informática (o material de planilhas já veio da terça passada).
    linhas.append("responder|inf-01|D|80|bateria-inf|2027-03-17 09:20:00")
    linhas.append("responder|inf-02|B|95|bateria-inf|2027-03-17 09:22:00")
    # As notas: três revisadas, duas favoritas; as observações da Evolução.
    for nota, quando in (("lp-crase", "2027-03-13 08:20:00"), ("ce-principios", "2027-03-13 08:35:00"),
                         ("rl-porcentagem", "2027-03-13 08:50:00")):
        linhas.append(f"revisar|{nota}|1|{quando}")
    linhas.append("favoritar|ce-anulacao-revogacao|2027-03-10 21:05:00")
    linhas.append(f"crono|{pasta / 'observacoes.json'}|2027-03-16 21:00:00")
    return "\n".join(linhas) + "\n"


# ---- A conversa de exemplo com o agente ------------------------------------------------------------

PEDIDO = "Como foi a minha semana?"
EVENTOS = [
    ("texto", "Vou olhar o seu desempenho dos últimos 7 dias."),
    ("ferramenta", "Rodou: mentoria-agente desempenho --dias 7"),
]
RESPOSTA = """Semana completa: **15 de 15 blocos** e o Simulado 1 com **12 de 16**.

- **Português** foi de 2 de 4 na bateria para 3 de 4 no simulado.
- **Atos administrativos** ainda confundem anulação e revogação.

Hoje ficaram planilhas e segurança, com a bateria de informática, e uma revisão curta de crase."""


def finalizar(banco: Path) -> None:
    con = sqlite3.connect(banco)
    con.create_function("ator_atual", 0, lambda: "agente")
    con.create_function("diario_quieto", 0, lambda: 0)
    instante = f"{HOJE.isoformat()} 08:30:00"
    con.executescript("""
        DELETE FROM notificacao;
        DELETE FROM pedido;
        DELETE FROM configuracao WHERE chave NOT IN ('cargo_ativo');
        UPDATE abertura SET aberto = 0;
    """)
    # O primeiro cartão do Edital aberto, com a Sintaxe aberta (o tutorial mostra um tópico e o
    # cursor marca o que falta estudar nela).
    for aberto in (item("lingua-portuguesa"), item("lingua-portuguesa", "sintaxe")):
        con.execute("INSERT OR REPLACE INTO abertura (item, aberto) VALUES (?, 1)", (aberto,))
    con.execute(
        "INSERT INTO agente_ia (id, tipo, comando, versao, modelos, esforcos, modelo, esforco, "
        "registrado_em, teste_em, teste_ok, teste_mensagem) VALUES (1, 'claude', 'claude', "
        "'exemplo', '[]', '[]', '', '', ?, ?, 1, 'Conectado.')", (instante, instante))
    # O uso da conta, como a CLI informa (a parada do agente em Configurações mostra as janelas).
    con.execute("UPDATE agente_ia SET uso_em = ? WHERE id = 1", (instante,))
    con.executemany(
        "INSERT INTO agente_ia_janela (ordem, nome, usado, volta_em, minutos) VALUES (?, ?, ?, ?, ?)",
        [(0, "Janela de 5 horas", 34.0, f"{(HOJE + timedelta(days=1)).isoformat()} 02:00:00", 300),
         (1, "Semanal", 58.0, f"{(HOJE + timedelta(days=5)).isoformat()} 09:00:00", 10080)])
    con.execute("INSERT INTO assistente_conversa (id, tipo, criada_em, atualizada_em, cargo) "
                "VALUES (1, 'claude', ?, ?, ?)", (instante, instante, CARGO))
    con.execute(
        "INSERT INTO assistente_turno (id, conversa, origem, pedido, contexto, estado, modelo, "
        "esforco, resposta, criado_em, iniciado_em, terminado_em) VALUES (1, 1, 'chat', ?, '', "
        "'concluido', '', '', ?, ?, ?, ?)", (PEDIDO, RESPOSTA, instante, instante, instante))
    for tipo, texto in EVENTOS + [("texto", RESPOSTA)]:
        con.execute("INSERT INTO assistente_evento (turno, tipo, texto, criado_em) "
                    "VALUES (1, ?, ?, ?)", (tipo, texto, instante))
    con.execute("INSERT INTO configuracao (chave, valor) VALUES ('tutorial_hoje', ?)",
                (HOJE.isoformat(),))
    con.commit()
    problemas = con.execute("PRAGMA foreign_key_check").fetchall()
    if problemas:
        raise SystemExit(f"chaves estrangeiras quebradas: {problemas[:5]}")
    con.execute("PRAGMA journal_mode = DELETE")
    con.execute("VACUUM")
    con.close()


def main() -> int:
    headless = (Path(sys.argv[1]) if len(sys.argv) > 1
                else RAIZ / "out" / "debug" / "bin" / "mentoria-headless")
    if not headless.is_file():
        print(f"não achei o {headless}: rode ./build.sh antes", file=sys.stderr)
        return 1
    with tempfile.TemporaryDirectory() as tmp:
        pasta = Path(tmp)
        for nome, conteudo in (("edital", edital()), ("materiais", materiais()), ("notas", notas()),
                               ("questoes", questoes()), ("plano", plano()),
                               ("discursivas", discursivas()), ("correcoes", correcoes()),
                               ("observacoes", observacoes())):
            (pasta / f"{nome}.json").write_text(json.dumps(conteudo, ensure_ascii=False, indent=1))
        (pasta / "roteiro.txt").write_text(roteiro(pasta))
        (pasta / "capturas").mkdir()
        banco = pasta / "exemplo.db"
        feito = subprocess.run(
            [str(headless), "--banco", ":memory:", "--roteiro", str(pasta / "roteiro.txt"),
             "--screen", "cronograma", "--theme", "escuro", "--date", HOJE.isoformat(),
             "--hora", "21:00", "--out", str(pasta / "capturas"), "--gravar", str(banco)],
            capture_output=True, text=True)
        if feito.returncode != 0 or not banco.is_file():
            print(feito.stdout + feito.stderr, file=sys.stderr)
            return 1
        finalizar(banco)
        dados = banco.read_bytes()
    SAIDA.parent.mkdir(parents=True, exist_ok=True)
    SAIDA.write_bytes(struct.pack("<Q", len(dados)) + zlib.compress(dados, 9))
    print(f"{SAIDA}: {len(dados)} bytes, {SAIDA.stat().st_size} comprimidos, hoje = {HOJE}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
