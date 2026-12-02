-- volume_gerar_recentes.sql — o que o teste de volume gera dos domínios mais novos que o esquema 24
-- (as discursivas, migrações 36 a 43; a conversa com o agente, 35; as notificações, 33): roda
-- depois de volume_gerar.sql, com as tabelas temporárias dele, e só num banco que já tem essas
-- tabelas (os testes de migração geram sobre o esquema 24). As linhas do diário destes domínios
-- não são escritas (o diário de volume_gerar.sql já fechou).

-- ---- As discursivas, a conversa com o agente e as notificações ---------------------------------

SELECT 'fase', 'discursivas';

-- Uma discursiva a cada 50 questões, os quatro tipos em rodízio, cada uma num tópico. A curta tem
-- o gabarito e três respostas conferidas; as outras, duas respostas (uma folha de ~1.400
-- caracteres, uma linha a cada 70) corrigidas pelo agente, com o documento e seis apontamentos.
CREATE TEMP TABLE vol_folha (texto TEXT);
INSERT INTO vol_folha VALUES (replace(hex(zeroblob(20)), '00',
    'A Administração obedece à legalidade, à impessoalidade e à eficiência. '));

INSERT INTO discursiva (chave, tipo, titulo, enunciado, respostas, padrao, linhas_min, linhas_max,
                        tempo_min, dificuldade, origem, estado, validacao, validada_em, versao,
                        autor, lote, criado_em, alterado_em)
SELECT printf('disc-%05d', n),
       CASE n % 4 WHEN 0 THEN 'curta' WHEN 1 THEN 'discursiva' WHEN 2 THEN 'redacao'
                  ELSE 'peca' END,
       printf('Discursiva %d: os princípios no caso concreto', n),
       printf('Explique, com base na Constituição e na doutrina, como os princípios da ' ||
              'Administração se aplicam à situação %d. Fundamente cada afirmação.', n),
       iif(n % 4 = 0, json_array('legalidade', 'princípio da legalidade'), NULL),
       iif(n % 4 = 0, NULL, 'Espera-se a definição de cada princípio, o caso e a conclusão.'),
       iif(n % 4 = 0, NULL, 15), iif(n % 4 = 0, NULL, 30), iif(n % 4 = 0, NULL, 60), 'media',
       'gerada', 'validada', 'Conferida contra a legislação vigente.', date(p.inicio), 1,
       'claude', 'volume-discursivas', datetime(p.inicio), datetime(p.inicio)
FROM vol_n, vol_p AS p WHERE n <= p.q / 50;

INSERT INTO discursiva_item (discursiva, item, ordem, principal)
SELECT printf('disc-%05d', n), t.chave, 0, 1
FROM vol_n, vol_p AS p JOIN vol_topico AS t ON t.i = n % p.nt
WHERE n <= p.q / 50;

INSERT INTO discursiva_resposta (discursiva, versao, numero, texto, linhas, segundos, conferida,
                                 enviada_em)
SELECT d.chave, 1, r.n,
       iif(d.tipo = 'curta', iif(r.n = 2, 'princípio da legalidade', 'eficiência'),
           (SELECT texto FROM vol_folha)),
       iif(d.tipo = 'curta', '[0]',
           (SELECT json_group_array((x.n - 1) * 70) FROM vol_n AS x WHERE x.n <= 20)),
       600 + r.n * 60, iif(d.tipo = 'curta', iif(r.n = 2, 'certa', 'errada'), NULL),
       datetime(date(p.inicio, printf('+%d days',
                                      (CAST(substr(d.chave, 6) AS INTEGER) * 7 + r.n * 3)
                                          % p.dias)), '+20:00:00')
FROM discursiva AS d, vol_p AS p
JOIN vol_n AS r ON r.n <= iif(d.tipo = 'curta', 3, 2)
WHERE d.lote = 'volume-discursivas';

INSERT INTO discursiva_correcao (resposta, veredito, nota, nota_max, resumo, documento, autor,
                                 corrigida_em)
SELECT r.id, iif(r.numero = 1, 'parcial', 'certa'), iif(r.numero = 1, 6500, 9000), 10000,
       'A estrutura está boa; falta fundamentar a eficiência com a jurisprudência.',
       replace((SELECT texto FROM vol_modelo WHERE nome = 'observacao'), '{TITULO}',
               '**A correção.**'),
       'claude', datetime(r.enviada_em, '+1 day')
FROM discursiva_resposta AS r JOIN discursiva AS d ON d.chave = r.discursiva
WHERE d.lote = 'volume-discursivas' AND d.tipo <> 'curta';

INSERT INTO discursiva_apontamento (resposta, numero, tipo, trecho, inicio, fim, titulo,
                                    comentario)
SELECT c.resposta, a.n,
       CASE a.n % 4 WHEN 0 THEN 'erro' WHEN 1 THEN 'atencao' WHEN 2 THEN 'acerto'
                    ELSE 'sugestao' END,
       substr(r.texto, (a.n - 1) * 210 + 1, 40), (a.n - 1) * 210, (a.n - 1) * 210 + 40,
       printf('Apontamento %d', a.n), 'Cite o artigo da Constituição que sustenta a afirmação.'
FROM discursiva_correcao AS c JOIN discursiva_resposta AS r ON r.id = c.resposta
JOIN vol_n AS a ON a.n <= 6;

SELECT 'fase', 'assistente';

-- Uma conversa longa com o agente no cargo: 200 pedidos concluídos, cada um com o texto da
-- resposta (~1.300 caracteres de markdown) e três ferramentas; e 30 notificações, as últimas 5
-- ativas.
INSERT INTO assistente_conversa (tipo, sessao, criada_em, atualizada_em, cargo)
SELECT 'claude', 'volume-sessao', datetime(p.inicio), datetime(p.hoje), p.cargo FROM vol_p AS p;

INSERT INTO assistente_turno (conversa, origem, pedido, contexto, estado, modelo, esforco,
                              resposta, criado_em, iniciado_em, terminado_em)
SELECT (SELECT max(id) FROM assistente_conversa), iif(n % 5 = 0, 'sugestao', 'chat'),
       printf('Pedido %d: como está o meu andamento e o que estudo amanhã?', n),
       'tela Cronograma', 'concluido', '', '',
       replace((SELECT texto FROM vol_modelo WHERE nome = 'observacao'), '{TITULO}',
               printf('**Resposta %d.**', n)),
       datetime(date(p.hoje, printf('-%d days', 200 - n)), '+21:00:00'),
       datetime(date(p.hoje, printf('-%d days', 200 - n)), '+21:00:01'),
       datetime(date(p.hoje, printf('-%d days', 200 - n)), '+21:03:00')
FROM vol_n, vol_p AS p WHERE n <= 200;

INSERT INTO assistente_evento (turno, tipo, texto, criado_em)
SELECT t.id, iif(e.n = 4, 'texto', 'ferramenta'),
       iif(e.n = 4, t.resposta, printf('Rodou: mentoria-agente topicos --pagina %d', e.n)),
       t.iniciado_em
FROM assistente_turno AS t JOIN vol_n AS e ON e.n <= 4
WHERE t.conversa = (SELECT max(id) FROM assistente_conversa)
ORDER BY t.id, e.n;

INSERT INTO notificacao (versao, chave, tipo, titulo, texto, contexto, acao_rotulo, acao_tela,
                         acao_alvo, acao_etapa, duracao, progresso, estimativa, estado, cargo, ator,
                         criada_em, atualizada_em, encerrada_em)
SELECT 1, printf('volume-%02d', n),
       CASE n % 4 WHEN 0 THEN 'sucesso' WHEN 1 THEN 'info' WHEN 2 THEN 'alerta'
                  ELSE 'processamento' END,
       printf('Aviso %d do agente', n), 'O plano de amanhã está pronto, com duas baterias.', '',
       '', '', '', '', 0, iif(n % 4 = 3, 40, -1), 0, iif(n > 25, 'ativa', 'acionada'), p.cargo,
       'agente', datetime(date(p.hoje, printf('-%d days', 30 - n)), '+08:00:00'),
       datetime(date(p.hoje, printf('-%d days', 30 - n)), '+08:00:00'),
       iif(n > 25, NULL, datetime(date(p.hoje, printf('-%d days', 30 - n)), '+08:00:00'))
FROM vol_n, vol_p AS p WHERE n <= 30;
