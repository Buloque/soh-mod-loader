# Registro de progresso — port externo do Vanilla Mouse & Keyboard

Este arquivo registra o estado versionado do trabalho no repositório [`Buloque/soh-mod-loader`](https://github.com/Buloque/soh-mod-loader). O objetivo é portar progressivamente o projeto [`Buloque/vanilla-mouse-keyboard`](https://github.com/Buloque/vanilla-mouse-keyboard) para um mod externo carregado por ZIP, sem recompilar o Ship of Harkinian.

## Estado atual

O modloader externo Windows x64 está funcional e carrega plugins por `version.dll`. O plugin HUD DX11 externo foi validado pelo usuário como funcional, com desenho in-process, painel arrastável, clique, redimensionamento, slider, botão, texto bitmap, DPI scaling, restauração de estado D3D11 e resize sem crash.

O plugin de diagnóstico `02_InputDiagnostic.dll` também está funcional como observador. Ele registra mensagens Win32, raw input, foco, DPI, resize, troca de janela e resumo de sessão, sem modificar gameplay.

O plugin `03_VanillaMouseKeyboard.dll` foi avançado para a Fase 5 em modo shadow observer guardado. Ele registra fingerprint PE com timestamp, valida a build Ackbar Delta 9.2.3 exata e permanece sem hook enquanto as assinaturas de runtime não forem revisadas.

Na Fase 6 foi adicionada a ferramenta offline `tools/derive_runtime_candidates.py`.
Ela procura referências RIP-relative para anchors textuais no PE privado, mas
emite somente candidatos com `reviewed=false` e `runtime_enabled=false`. Na
build exata foram encontrados 8 anchors e 0 xrefs diretos no `.text`; portanto
nenhuma assinatura foi habilitada e o plugin continua sem hooks, sem acesso a
`PlayState` e sem mutação de input.

## Commits relevantes

- `b91b3b9` — decodificação de raw input e rastreamento de troca de janela.
- `112e436` — filtro de janelas auxiliares no input-probe.
- `b8cc983` — esqueleto da etapa 2 do port externo.

## Correção do input-probe

O primeiro teste revelou alternância contínua entre swap chains auxiliares. O probe chegava a registrar aproximadamente 805 `window_attached`, 796 `window_detached` e 400 candidatos rejeitados.

A correção passou a rejeitar:

- janelas com área cliente menor que `320×200`;
- janelas minimizadas ou inválidas;
- candidatos que não estão em primeiro plano durante a seleção inicial;
- trocas para candidatos que não sejam a janela em primeiro plano;
- trocas rápidas com debounce.

Depois que a janela do SoH deixou de ficar extremamente reduzida, a execução final registrada no arquivo de logs teve 1.419 eventos, um `present_hook`, um `window_attached` e nenhum `window_detached`. O log completo mais recente contém 20.574 registros e pode ser consultado no repositório privado de logs: [`input-diagnostic.jsonl`](https://github.com/Buloque/Dev_logs/blob/main/input-diagnostic.jsonl).

## Etapa 2 implementada

Arquivos adicionados:

- `plugins/03_VanillaMouseKeyboard.cpp` — entrada do plugin e logging.
- `plugins/vanilla_runtime_bridge.h` — contrato interno do bridge.
- `plugins/vanilla_runtime_bridge.cpp` — fingerprint do módulo PE e scanner seguro.
- `tests/test_vanilla_mouse_keyboard_structure.py` — testes estruturais.
- `docs/VANILLA_MOUSE_KEYBOARD_PORT.md` — planejamento e arquitetura do port.

O bridge atualmente registra:

- caminho e nome do executável;
- tamanho do arquivo;
- hash FNV-1a 64-bit;
- base e tamanho da imagem PE;
- assinaturas candidatas para `play_update`, `input_update` e `game_state_main`;
- validação de endereço em seção executável com `VirtualQuery`.
- timestamp PE e manifesto da build conhecida;
- estado explícito `runtime_bridge_shadow;attached=false` quando não há assinaturas revisadas.

As assinaturas continuam desabilitadas porque a análise estática do PE não forneceu, por si só, padrões suficientemente revisados para os três pontos. O plugin não instala hooks, não acessa `PlayState`, `Player`, câmera ou `Input`, não injeta botões e não chama `SendInput`, `PostMessage` ou `SetCursorPos`.

### Fase 5 — resultado da análise da build real

- SHA-256: `EF4470BBE7B7C7277662438190177AB9045FED3E61E77F3ECFA92A75028F5377`;
- tamanho: `41184256` bytes;
- timestamp PE: `0x6AE85AC8` (`2026-11-02T09:41:28Z`);
- imagem PE: `46944256` bytes (`0x2CC5000`);
- FNV-1a64: `0x986547b145b215d3`;
- resultado: manifesto reconhecido, mas `runtime_bridge_ready=false` e `attached=false` por ausência de assinaturas revisadas.

O `soh.exe` foi mantido em handoff privado e não foi adicionado ao Git, ao pacote ou ao GitHub.

## Validações

Os 15 testes estruturais do projeto passaram. O build Windows/MSVC x64 do workflow [`Build Mod Loader Package`](https://github.com/Buloque/soh-mod-loader/actions/workflows/build-loader-package.yml) passou no workflow [`46506355964`](https://github.com/Buloque/soh-mod-loader/actions/runs/46506355964).

O ZIP desse build contém:

```text
version.dll
plugins/00_HelloWorld.dll
plugins/02_InputDiagnostic.dll
plugins/03_VanillaMouseKeyboard.dll
scripts/autorun/example.lua
```

SHA-256 do artefato validado localmente:

```text
0a0b0fba7849bd002d9bf6521b928e2f1a590565fed6a76735e8081ccf3e39da
```

## O que ainda não foi implementado

Ainda não existe:

- modo shadow lendo a estrutura interna de input do SoH;
- injeção de `BTN_A`;
- câmera ou mira por mouse;
- controles de pausa;
- arraste de itens;
- diálogos, lojas ou File Select por mouse;
- ocarina;
- adaptação de `PlayState`, `Player` ou câmera;
- assinaturas habilitadas para uma build real do SoH;
- suporte genérico para várias builds.
- catálogo de candidatos com fronteira de função e semântica revisadas por
  disassembly; a Fase 6 apenas automatiza a triagem inicial offline.

Portanto, o port ainda não deve ser considerado equivalente ao projeto original.

## Próxima sequência de trabalho

1. Obter a build exata do `soh.exe` usada pelo teste.
2. Registrar SHA-256, timestamp PE, tamanho da imagem e arquitetura.
3. Identificar e revisar as assinaturas de `Play_Update`, atualização de input e transição de `GameState`.
4. Habilitar uma build específica no manifesto do bridge.
5. Implementar modo shadow, sem escrita, registrando a estrutura de input por frame.
6. Validar gameplay, pausa, foco, resize e troca de `GameState`.
7. Implementar somente o primeiro botão virtual: clique esquerdo do mouse como `BTN_A`.
8. Adicionar liberação segura ao perder foco.
9. Prosseguir para pausa, câmera, gameplay, diálogos, ocarina e assets em etapas separadas.

A HUD DX11 e o `02_InputDiagnostic.dll` devem continuar sendo testados separadamente até que a coexistência entre os hooks inline de `Present` esteja formalmente validada.
