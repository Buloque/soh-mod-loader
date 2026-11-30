# Análise do novo input-probe

Fonte: [input-diagnostic.jsonl](https://github.com/Buloque/Dev_logs/blob/main/input-diagnostic.jsonl)

## Conclusão

A execução final foi estável. Depois que a janela do SoH deixou de ficar extremamente reduzida, o probe registrou apenas um `window_attached`, nenhum `window_detached` e nenhum ciclo rápido entre HWNDs. O hook `Present` foi instalado e permaneceu ativo.

## Separação das execuções

O arquivo contém nove execuções do plugin. As duas execuções das 20:03–20:04 ainda apresentaram o problema antigo, com 399 anexações e 398 desanexações por execução. Elas alternaram entre dois HWNDs, indicando que foram feitas antes da correção do tamanho da janela ou enquanto a janela ainda estava em estado inadequado.

As execuções posteriores mostram a evolução:

- 20:14–20:16: um HWND anexado, sem desanexação; candidatos auxiliares foram rejeitados.
- 20:16–20:16: nenhum HWND anexado; todos os candidatos foram rejeitados, comportamento compatível com a janela ainda não estar válida ou em primeiro plano.
- 20:17–20:17: um HWND anexado, sem desanexação; candidatos pequenos foram rejeitados.
- 20:18–20:19: um HWND anexado, sem desanexação e sem alternância.

Na execução final, o plugin registrou 1.419 eventos, um `present_hook`, um `window_attached` para o HWND `1317414` e nenhum `window_detached`. Isso confirma que o filtro passou a evitar a alternância contínua entre swap chains auxiliares.

## Eventos relevantes do arquivo completo

O log contém 20.574 registros. Foram registrados 4.516 eventos `wm_input`, 1.140 eventos `raw_input_mouse`, 2.085 movimentos de mouse, 541 `wm_keydown`, 94 `wm_keyup`, 129 eventos de botão do mouse, 32 eventos de roda, 33 eventos de foco e 3 eventos `wm_dpichanged`.

Também foram registrados 7.204 candidatos rejeitados: 4.505 por `auxiliary_window_too_small` e 2.699 por `invalid_or_minimized_client`. Isso indica que as janelas auxiliares continuaram sendo encontradas, mas deixaram de ser aceitas como a janela do jogo.

## Próximo passo

A seleção de janela está suficientemente estável para continuar o port arquitetural. Ainda é recomendável um teste adicional com a HUD `01_VisibleNotification.dll` instalada separadamente, porque a HUD e o input-probe fazem hooks inline independentes em `Present`. A injeção de ações virtuais e o acesso a gameplay devem continuar adiados até validar essa coexistência.
