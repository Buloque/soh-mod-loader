# Port completo do Vanilla Mouse/Keyboard para o SoH Mod Loader

## Etapa 6 implementada: catálogo offline de candidatos

A Fase 6 adiciona `tools/derive_runtime_candidates.py`, uma ferramenta offline
que lê uma cópia do PE x64 fornecida pelo usuário, localiza anchors textuais e
procura referências RIP-relative no `.text`. O resultado é um JSON de revisão:
todos os candidatos começam com `reviewed=false` e `runtime_enabled=false`.
O binário analisado nunca é alterado e o relatório não é incluído no Git.

Na build privada exata desta etapa, os 8 anchors encontrados não produziram
xrefs diretos no `.text` (`candidates=0`). Isso confirma que as strings usadas
na primeira investigação não são, sozinhas, uma âncora suficiente para derivar
`Play_Update`, a atualização de input ou a transição de `GameState`. Nenhuma
assinatura foi habilitada e o plugin continua sem hooks e sem mutação de input.

O relatório reproduzível foi salvo fora do repositório em
`/home/ubuntu/analysis/phase6-runtime-candidates.json`.

## Etapa 5 implementada: shadow observer guardado

O target `03_VanillaMouseKeyboard.dll` foi avançado para um modo shadow observador guardado. Ele continua somente leitura: identifica o módulo principal, registra o fingerprint PE completo (incluindo timestamp), valida o manifesto da build exata e prepara a busca em seções executáveis. Ele não instala hooks, não acessa `PlayState`, `Player`, câmera ou `Input`, e não injeta ações.

As entradas `play_update`, `input_update` e `game_state_main` continuam no scanner como assinaturas desabilitadas. A build exata já foi identificada, mas `runtime_bridge_ready` permanece falso até que os três padrões sejam derivados e revisados individualmente. Assim, mesmo a build conhecida carrega o plugin sem hook em vez de receber um AOB especulativo.

O log esperado inclui `runtime_bridge_fingerprint`, uma linha `runtime_bridge_signature` para cada símbolo, `runtime_bridge_ready=false; reason=reviewed_shadow_signatures_missing` e `runtime_bridge_shadow=...;attached=false`. Esse último campo é uma trava explícita: nenhum endereço é chamado enquanto as assinaturas não forem revisadas.

### Manifesto observado da build

```text
build_id=ocarina-coop-7b912675f2e0627fb5c9a7e4a5ae937e574160f1
platform=windows-x64
file=soh.exe
size=41184256
sha256=EF4470BBE7B7C7277662438190177AB9045FED3E61E77F3ECFA92A75028F5377
fnv1a64=0x986547b145b215d3
pe_timestamp=0x6ae85ac8 (2026-11-02T09:41:28Z)
image_size=46944256 (0x2cc5000)
```

O executável foi usado somente para análise privada e não faz parte do repositório, do ZIP ou dos workflows.

## Estado

Este documento fixa o primeiro alvo do port e separa o que será implementado como plugin externo do que precisa de um adaptador ABI no engine do Ship of Harkinian.

**Primeiro alvo:** `cranebeaker/ocarina-coop`  
**Commit-base:** `7b912675f2e0627fb5c9a7e4a5ae937e574160f1`  
**Patch de referência:** `Buloque/vanilla-mouse-keyboard`, `patches/0001-vanilla-mouse-keyboard-soh.patch` e `patches/0002-vanilla-mouse-keyboard-libultraship.patch`

O port não copiará o código-fonte completo do jogo para este repositório. O fork continuará sendo uma dependência de build/ABI do alvo, e o repositório do modloader conterá o plugin, os headers de contrato, manifests, assinaturas e scripts de empacotamento.

## Por que é necessário um adaptador ABI

O mod original é um patch de fonte, não uma biblioteca. Ele altera diretamente:

- `Mouse.cpp` e os callbacks de câmera/escudo/quickspin;
- `Play_Update`, antes do consumo de `Input`;
- `MessageContext` para escolhas, texto, lojas e ocarina;
- overlays de File Select, pausa/KaleidoScope e Boss Rush;
- `z_player.c` para a regra Chat/F e roll;
- `Audio_GetOcaInput` para notas e pitch;
- `Fast3dGui`/DXGI para coordenadas e liberação de botões;
- registro de assets e fallback de texturas.

Uma DLL externa não pode assumir que esses símbolos C++ ou layouts privados sejam estáveis. O port usará uma camada `SohExternalModApi` com funções C, versões explícitas, ponteiros opacos e callbacks registrados no ponto exato do ciclo de atualização.

## Contrato mínimo previsto

```cpp
#define SOH_EXTERNAL_MOD_API_VERSION 1u

struct SohExternalFrameContext;
struct SohExternalInput;
struct SohExternalUiState;
struct SohExternalMouseSnapshot;

struct SohExternalModApi {
    uint32_t api_version;
    uint32_t struct_size;
    const char* build_id;

    bool (*is_ready)();
    bool (*get_ui_state)(SohExternalUiState* out);
    bool (*get_mouse_snapshot)(SohExternalMouseSnapshot* out);

    bool (*register_pre_input)(void (*callback)(SohExternalInput*, void*), void* userdata);
    bool (*register_post_input)(void (*callback)(SohExternalInput*, void*), void* userdata);
    bool (*register_frame)(void (*callback)(const SohExternalFrameContext*, void*), void* userdata);
    bool (*register_ocarina)(void (*callback)(SohExternalInput*, void*), void* userdata);
    bool (*register_shutdown)(void (*callback)(void*), void* userdata);

    void (*log)(int severity, const char* plugin, const char* message);
};
```

As funções que recebem estruturas internas devem receber apenas tipos de largura fixa e `struct_size` validado. Nenhum `Player*`, `Camera*` ou `PlayState*` deve ser exposto ao Lua.

## Módulos do port

```text
03_VanillaMouseKbd.dll
├── raw_input.cpp              captura teclado/mouse e bordas
├── capture_policy.cpp         foco, Alt, Ship UI, ImGui e menus
├── viewport.cpp               conversão para 320x240 usando GameImageRect
├── gameplay_input.cpp        B/R, Chat/F, composição de Input
├── camera.cpp                 terceira pessoa, primeira pessoa, escudo e quickspin
├── ocarina.cpp                notas, pitch e bloqueio do analógico
├── message_bridge.cpp         texto, escolhas e snapshot de clique
├── file_select_bridge.cpp     File Select, Copy/Erase e nome
├── pause_bridge.cpp           pausa, inventário, mapas e arraste de item
├── shop_bridge.cpp            prateleiras e compra
├── boss_rush_bridge.cpp       menu, setas, roda e Start
├── prompts.cpp                escolha de textura e fallback vanilla
└── plugin.cpp                 ciclo de vida e registro no host
```

## Ordem de execução obrigatória

```text
bootstrap pronto
  ↓
external API validada por build_id/hash
  ↓
Raw Input e política de captura
  ↓
callback pre_input
  ├── Chat/F → A
  ├── mouse esquerdo → B em gameplay
  ├── mouse direito → R em gameplay
  └── comandos virtuais compostos, sem apagar input físico
  ↓
callback ocarina
  ↓
GameState/Player vanilla
  ↓
MessageFrame e snapshot consumível
  ↓
callbacks de atores/lojas
  ↓
callback frame
  ├── câmera
  ├── quickspin
  ├── troca de alvo
  └── dispatch de eventos externos
```

A ordem é essencial. O patch original chama a injeção de input antes do restante do `Play_Update`, e o snapshot de mensagem é consumido posteriormente por lojas e atores. Polling independente não reproduz essa semântica.

## Manifesto da primeira build

A implementação deve gerar o manifesto abaixo após compilar o `soh.exe` alvo. Os campos de hash e PE ainda precisam ser preenchidos a partir do binário final, não apenas do commit-fonte:

```json
{
  "build_id": "ocarina-coop-7b912675f2e0627fb5c9a7e4a5ae937e574160f1",
  "repository": "cranebeaker/ocarina-coop",
  "source_commit": "7b912675f2e0627fb5c9a7e4a5ae937e574160f1",
  "platform": "windows-x64",
  "soh_sha256": "REQUIRED_FROM_BUILT_EXE",
  "pe_timestamp": "REQUIRED_FROM_BUILT_EXE",
  "image_size": "REQUIRED_FROM_BUILT_EXE",
  "pointer_size": 8,
  "external_api_version": 1,
  "supports": {
    "pre_input": true,
    "post_input": true,
    "frame": true,
    "ocarina": true,
    "message_snapshot": true,
    "ui_state": true,
    "shutdown": true
  }
}
```

Sem `soh_sha256`, `pe_timestamp` e `image_size` validados, o plugin deve carregar em modo inativo e registrar o motivo. Ele nunca deve aplicar AOBs especulativos.

## Cobertura funcional do port

### Gameplay

- mouse esquerdo como ataque/B;
- mouse direito como escudo/R;
- câmera em terceira e primeira pessoa;
- escudo seguindo deslocamento do mouse;
- quickspin por gesto circular;
- troca de alvo durante Z-targeting;
- Chat/F como interação sem roll;
- foco, Alt-Tab, cursor e captura automática.

### Ocarina

- notas configuráveis de teclado;
- clique esquerdo como A no modo tradicional;
- bloqueio do analógico quando uma nota é pressionada;
- pitch por arrasto no ponto correto do fluxo de áudio;
- suporte a tocar livremente, playback, sapos, memória e espantalho.

### Menus e mensagens

- título e avanço de demo;
- File Select, quest, Randomizer e Boss Rush;
- Copy/Erase e confirmações;
- nome do arquivo NTSC/PAL;
- pausa, equipamento, itens, mapas e arraste para botões C;
- caixas de diálogo e escolhas de duas/três opções;
- lojas e prateleiras;
- prompts de mouse com fallback quando o controle estiver ativo.

## Critérios de aceite

O port só será considerado completo quando, no fork-alvo:

1. `EnableMouse=0` preservar o comportamento vanilla;
2. controle físico continuar funcionando sem perder botões/eixos;
3. mouse, teclado e controle puderem coexistir;
4. menus e gameplay não consumirem a mesma borda de clique duas vezes;
5. foco perdido liberar botões e cursor;
6. tela 4:3, widescreen, ultrawide e Advanced Resolution usarem o viewport real;
7. assets ausentes caírem para prompts vanilla sem crash;
8. cada modo de ocarina listado funcionar;
9. diálogos, lojas e File Select não avançarem duas caixas por clique;
10. build incompatível desabilitar o plugin sem fechar o jogo;
11. shutdown remover callbacks e hooks sem usar `DLL_PROCESS_DETACH` para trabalho pesado;
12. o workflow Windows produzir `03_VanillaMouseKbd.dll` e o pacote de assets.

## Limitações conhecidas do primeiro alvo

- O fork/commit não é uma release oficial do SoH.
- O binário final precisa ser compilado para obter os hashes PE e assinaturas reais.
- O port não deve ser usado com outro build até existir um manifesto adicional.
- A ponte de teste `SOH_DEV_BRIDGE` do patch original não deve ser incluída em Release.
- ROMs, `oot.o2r` e arquivos proprietários do jogo não fazem parte do repositório ou do pacote.
