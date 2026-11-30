# Relatório técnico: SoH Mod Loader & Script Bridge

**Projeto:** `Buloque/soh-mod-loader`  
**Plataforma-alvo:** Windows x64  
**Aplicação-alvo:** Ship of Harkinian  
**Status:** infraestrutura inicial implementada; integração profunda com o jogo ainda planejada

## 1. Resumo executivo

O projeto implementa a base de um modloader externo para o Ship of Harkinian sem modificar nem recompilar o executável oficial do jogo. A entrada do sistema é uma DLL chamada `version.dll`, colocada ao lado de `soh.exe`. Essa DLL funciona como um proxy para a DLL legítima do Windows e, em paralelo, inicia um carregador de plugins.

Os plugins são DLLs independentes localizadas em `./plugins/`. Eles são descobertos, ordenados alfabeticamente e inicializados por meio de uma pequena API C estável. Essa separação permite adicionar funcionalidades como hooks, scripts Lua, mouse/teclado e ferramentas de depuração sem transformar a DLL proxy em um componente monolítico.

A arquitetura prevista para a versão completa é:

```text
soh.exe
  │
  └── version.dll                          [bootstrapper/proxy]
        ├── carrega System32\\version.dll  [encaminhamento de API]
        └── carrega plugins/*.dll
              ├── CoreServices.dll         [eventos e serviços]
              ├── ScriptLoader.dll         [Lua/sol2]
              ├── SoHHooks.dll             [hooks do jogo]
              └── VanillaMouseKbd.dll     [input e câmera]
```

A versão atual já possui o bootstrapper, o carregamento ordenado de plugins, o contrato de inicialização e um plugin de teste. Ela ainda não acessa estruturas internas do SoH, não instala MinHook e não hospeda Lua.

## 2. Objetivos do sistema

O modloader foi projetado para oferecer:

- instalação por extração de arquivos, sem fork do Ship of Harkinian;
- múltiplos plugins independentes no mesmo processo;
- carregamento determinístico por nome de arquivo;
- compatibilidade com a DLL `version.dll` real do Windows;
- um contrato de plugin pequeno e estável;
- futura integração com hooks, Lua/sol2, input e câmera;
- isolamento entre a infraestrutura do loader e a lógica específica de cada mod.

A arquitetura não pretende tornar offsets internos ou assinaturas do SoH estáveis por si só. Cada versão do jogo deve ser identificada e validada separadamente.

## 3. Estrutura do repositório

```text
soh-mod-loader/
├── .github/
│   └── workflows/
│       └── build.yml
├── CMakeLists.txt
├── README.md
├── include/
│   └── soh_plugin_api.h
├── plugins/
│   └── 00_HelloWorld.cpp
├── scripts/
│   └── autorun/
│       └── example.lua
├── src/
│   └── version_proxy.cpp
└── docs/
    └── RELATORIO_ARQUITETURA.md
```

### 3.1 `version_proxy.cpp`

É a implementação da `version.dll` externa. Ela tem duas responsabilidades:

1. encaminhar as funções públicas esperadas da DLL de versão do Windows para `System32\\version.dll`;
2. iniciar, fora do `DllMain`, o carregamento dos plugins do modloader.

A DLL real é carregada por caminho absoluto e com `LOAD_LIBRARY_SEARCH_SYSTEM32`, reduzindo o risco de a própria proxy ser carregada novamente por engano.

### 3.2 `soh_plugin_api.h`

Define o contrato de comunicação entre o loader e os plugins. Na implementação inicial, o contexto inclui:

- versão da API;
- diretório do jogo;
- diretório dos plugins;
- função de log baseada em `OutputDebugStringW`.

A API deverá evoluir para incluir serviços controlados, como registro de callbacks de frame, acesso a snapshots e enfileiramento de comandos.

### 3.3 `00_HelloWorld.dll`

É um plugin mínimo usado para validar:

- descoberta do arquivo;
- carregamento da DLL;
- resolução de `SohPluginInitialize`;
- passagem do contexto;
- emissão de mensagens de log.

Ele não acessa o SoH e não instala hooks.

### 3.4 GitHub Actions

O workflow `Build Windows x64` usa `windows-2022`, configura o CMake com Visual Studio 2022 x64, compila a configuração Release e publica `build/package` como artefato da execução.

## 4. Ciclo de inicialização

O ciclo completo é o seguinte:

```text
1. Windows inicia soh.exe
2. O loader encontra ./version.dll
3. version.dll entra em DllMain
4. DllMain desabilita notificações de thread
5. DllMain cria uma thread de bootstrap e retorna rapidamente
6. A thread carrega System32\\version.dll
7. A thread determina a pasta do executável
8. A thread cria ./plugins se necessário
9. A thread enumera arquivos .dll
10. Os arquivos são ordenados alfabeticamente
11. Cada plugin é carregado com LoadLibraryW
12. SohPluginInitialize recebe o contexto do host
13. O plugin inicializado permanece carregado
14. O jogo continua sua inicialização normal
```

A ordem alfabética permite uma convenção simples:

```text
00_CoreServices.dll
01_ScriptLoader.dll
02_SoHHooks.dll
03_VanillaMouseKbd.dll
```

Quando houver dependências mais complexas, a solução preferível é um plugin de serviços centralizado, e não depender apenas da ordem dos nomes.

## 5. Por que não executar lógica pesada no `DllMain`

Durante `DLL_PROCESS_ATTACH`, o Windows mantém o loader lock. Operações como `LoadLibrary`, inicialização de VM, enumeração de diretórios, criação de objetos complexos ou instalação de hooks podem causar deadlocks ou estados parcialmente inicializados.

Por isso, o `DllMain` atual faz apenas:

```cpp
DisableThreadLibraryCalls(instance);
CreateThread(...);
return TRUE;
```

A thread criada executa o trabalho de bootstrap depois que o `DllMain` retorna. Em uma versão mais avançada, também será possível esperar por condições específicas, como a existência da janela principal ou a confirmação de que o módulo do jogo está pronto.

## 6. Encaminhamento de `version.dll`

O proxy exporta wrappers para funções como:

- `GetFileVersionInfoA/W`;
- `GetFileVersionInfoByHandle`;
- `GetFileVersionInfoExA/W`;
- `GetFileVersionInfoSizeA/W`;
- `GetFileVersionInfoSizeExA/W`;
- `VerFindFileA/W`;
- `VerInstallFileA/W`;
- `VerLanguageNameA/W`;
- `VerQueryValueA/W`.

Cada wrapper resolve a função na DLL real por `GetProcAddress` e repassa os argumentos originais. Se a função real ainda não tiver sido carregada, o wrapper retorna o valor de falha correspondente ao tipo da função.

O proxy não usa `version.lib` para evitar adicionar uma dependência de importação que pudesse causar recursão com o próprio `version.dll` local.

## 7. Chainloader de plugins

O chainloader busca somente arquivos com extensão `.dll` no diretório `plugins`. Para cada arquivo:

1. chama `LoadLibraryW`;
2. procura `SohPluginInitialize`;
3. rejeita DLLs sem esse export;
4. executa a inicialização dentro de proteção contra exceção SEH;
5. mantém o módulo carregado se a inicialização retornar `true`;
6. descarrega o módulo se a inicialização falhar.

Plugins válidos permanecem carregados durante toda a vida do processo. Essa decisão evita executar código de desligamento em um momento inseguro de `DLL_PROCESS_DETACH`.

O contrato atual é:

```cpp
extern "C" __declspec(dllexport)
bool SohPluginInitialize(const SohPluginContext* context);

extern "C" __declspec(dllexport)
void SohPluginShutdown();
```

A função de shutdown já faz parte do contrato, mas o loader inicial ainda não a invoca durante o encerramento. Essa integração pode ser adicionada em uma versão futura com uma política explícita de desligamento.

## 8. Evolução da API do host

Para suportar o Script Bridge, o contexto simples deverá evoluir para uma API de serviços, por exemplo:

```cpp
struct SohFrameEvent {
    float delta_seconds;
    void* play_state; // uso interno do host; não expor ao Lua
};

struct SohHostApi {
    uint32_t api_version;
    const wchar_t* game_directory;
    const wchar_t* plugin_directory;
    void (*log)(const wchar_t* message);

    bool (*register_frame_callback)(
        void (*callback)(const SohFrameEvent*, void*),
        void* userdata
    );

    void (*unregister_frame_callback)(
        void (*callback)(const SohFrameEvent*, void*),
        void* userdata
    );
};
```

O ponteiro de `play_state` pode existir internamente entre plugins nativos, mas nunca deve ser entregue diretamente a scripts Lua. A API Lua deve receber snapshots e resultados controlados.

## 9. Integração prevista com Lua

O Lua deve residir em um plugin separado, por exemplo `01_ScriptLoader.dll`, e não diretamente na `version.dll`.

Responsabilidades do `ScriptLoader`:

- criar uma instância isolada de `sol::state`;
- abrir apenas bibliotecas necessárias;
- carregar scripts de `./scripts/`;
- registrar eventos como `soh.on_frame`;
- executar funções Lua como `sol::protected_function`;
- registrar erros no log sem derrubar o processo;
- implementar hot-reload somente quando não houver callbacks em execução.

Bibliotecas Lua recomendadas inicialmente:

```cpp
lua.open_libraries(
    sol::lib::base,
    sol::lib::math,
    sol::lib::table,
    sol::lib::string
);
```

As bibliotecas `io`, `os`, `debug` e carregamento arbitrário de módulos devem permanecer desabilitados na primeira versão, salvo decisão explícita do usuário.

## 10. Hooks do Ship of Harkinian

Um plugin separado, `02_SoHHooks.dll`, deverá localizar funções internas do SoH e instalar trampolines com MinHook. Os pontos conceituais são:

| Ponto | Uso |
|---|---|
| Atualização de gameplay | publicar eventos de frame e atualizar o contexto ativo |
| Camada de input | mesclar teclado/mouse com controles existentes |
| Atualização da câmera | aplicar comandos de yaw, pitch e distância |

O fluxo esperado é:

```text
Função original do SoH
        │
        ├── trampoline original
        │
        └── callback do host
                ├── atualiza snapshot do player
                ├── atualiza snapshot da câmera
                ├── aplica comandos enfileirados
                └── dispara callbacks Lua
```

Regras obrigatórias:

- chamar sempre o trampoline original, salvo necessidade documentada;
- instalar hooks somente após resolver a versão do executável;
- validar que os endereços encontrados pertencem a uma região executável;
- remover ou desativar callbacks antes de invalidar o contexto do jogo;
- não executar Lua em threads concorrentes;
- não usar assinaturas de uma release em outra sem validação.

## 11. Resolução de endereços

A resolução deve usar duas camadas:

### 11.1 PDB

Se o PDB correspondente ao executável estiver disponível, usar `DbgHelp` para resolver símbolos por nome. Essa é a alternativa mais clara para desenvolvimento e depuração.

### 11.2 AOB scanning

Para releases distribuídas sem PDB, usar assinaturas de bytes com máscaras. O scanner deve:

1. obter o módulo principal com `GetModuleHandleW(nullptr)`;
2. localizar a seção `.text`;
3. verificar tamanho e permissões da seção;
4. procurar a assinatura;
5. rejeitar zero ou múltiplas ocorrências ambíguas;
6. validar prólogo, região e convenção da função;
7. registrar a versão que foi reconhecida.

Assinaturas e offsets devem ser organizados por versão:

```text
signatures/
├── soh-8.0.5.json
└── soh-9.x.json
```

O loader deve falhar de forma segura quando não reconhecer a versão, em vez de tentar aplicar hooks especulativos.

## 12. Exposição segura de player e câmera

O Lua não deve receber `Player*`, `Camera*`, `PlayState*`, `lightuserdata` ou endereços de memória. A camada nativa deve manter os ponteiros internamente e devolver cópias.

Tipos públicos seguros:

```cpp
struct SohVec3 {
    float x;
    float y;
    float z;
};

struct SohPlayerSnapshot {
    SohVec3 position;
    SohVec3 velocity;
    float yaw;
    float pitch;
    int health;
    int max_health;
    bool valid;
};

struct SohCameraSnapshot {
    SohVec3 position;
    float yaw;
    float pitch;
    float roll;
    float distance;
    bool valid;
};
```

A API Lua planejada pode ser:

```lua
soh.player.is_valid()
soh.player.get_state()
soh.player.get_position()
soh.player.set_position(x, y, z)
soh.player.get_yaw()
soh.player.set_yaw(yaw)

soh.camera.is_valid()
soh.camera.get_state()
soh.camera.set_yaw(yaw)
soh.camera.set_pitch(pitch)
soh.camera.set_distance(distance)
```

Cada leitura deve retornar uma cópia e cada escrita deve:

- verificar se o jogo está pronto;
- verificar `NaN` e infinito;
- limitar valores a intervalos razoáveis;
- validar a cena e o estado atual;
- executar no thread de gameplay;
- retornar sucesso ou erro estruturado.

Setters chamados por Lua devem preferencialmente gerar comandos em uma fila. O hook de frame consome essa fila no thread correto, valida novamente os valores e então altera o estado do jogo.

## 13. Invalidação de contexto

Ponteiros internos não são válidos para sempre. Eles devem ser invalidados quando:

- a cena muda;
- o `GameState` muda;
- o jogo entra em um estado sem player ativo;
- a câmera deixa de estar disponível;
- o módulo ou a release não são reconhecidos.

O Lua deve tratar a indisponibilidade normalmente:

```lua
local player = soh.player.get_state()

if not player.valid then
    return
end
```

A invalidação é preferível a tentar reutilizar um ponteiro antigo, pois um endereço reciclado pode apontar para uma estrutura diferente.

## 14. Layout de distribuição

O pacote final previsto é:

```text
Pasta_do_Ship_of_Harkinian/
├── soh.exe
├── version.dll
├── plugins/
│   ├── 00_CoreServices.dll
│   ├── 01_ScriptLoader.dll
│   ├── 02_SoHHooks.dll
│   └── 03_VanillaMouseKbd.dll
└── scripts/
    └── autorun/
        ├── custom_mechanics.lua
        └── camera_example.lua
```

A instalação deve ser reversível: remover `version.dll`, `plugins/` e `scripts/` deve restaurar o comportamento original do executável, desde que nenhum arquivo original tenha sido sobrescrito.

## 15. Falhas e comportamento esperado

| Falha | Comportamento seguro |
|---|---|
| `System32\\version.dll` não carrega | registrar erro e não carregar plugins dependentes |
| plugin sem `SohPluginInitialize` | ignorar e liberar a DLL |
| inicialização retorna `false` | registrar erro e liberar a DLL |
| plugin lança exceção na inicialização | capturar, registrar e liberar |
| versão do SoH desconhecida | não instalar hooks |
| assinatura AOB ambígua | rejeitar a assinatura |
| player/câmera indisponível | retornar snapshot inválido ou erro |
| script Lua falha | registrar erro e manter o jogo ativo |
| comando fora dos limites | rejeitar sem escrever na memória |

## 16. Status atual e lacunas

### Implementado

- projeto CMake orientado a MSVC x64;
- proxy `version.dll` sem link direto com `version.lib`;
- encaminhamento dos principais exports da DLL de versão;
- bootstrap fora do `DllMain`;
- descoberta alfabética de plugins;
- contrato inicial de plugin;
- plugin `00_HelloWorld.dll`;
- pacote de distribuição inicial;
- workflow de GitHub Actions para Windows x64;
- documentação de build e instalação.

### Ainda não implementado

- MinHook;
- PDB resolver;
- AOB scanner;
- identificação de versões do SoH;
- headers espelhados de `PlayState`, `Player` e `Camera`;
- `CoreServices.dll`;
- `ScriptLoader.dll` com Lua/sol2;
- fila de comandos de player/câmera;
- hooks reais de frame, input ou câmera;
- hot-reload de scripts;
- testes de integração com uma cópia real do SoH.

## 17. Roteiro recomendado

### Fase 1 — API e serviços

- separar `SohPluginContext` de `SohHostApi`;
- adicionar versão semântica da API;
- implementar log estruturado;
- criar `CoreServices.dll`;
- adicionar registro e remoção de callbacks.

### Fase 2 — Identificação do executável

- definir releases oficialmente suportadas;
- criar manifesto de versão;
- implementar PDB resolver;
- implementar AOB scanner com validação e logs.

### Fase 3 — Hook de frame

- adicionar MinHook;
- instalar um único hook de atualização;
- publicar `SohFrameEvent`;
- criar testes de falha para versões desconhecidas.

### Fase 4 — Script Bridge

- integrar Lua/sol2 estaticamente em `01_ScriptLoader.dll`;
- criar `soh.on_frame`;
- carregar scripts de `scripts/autorun`;
- capturar erros com `protected_function`.

### Fase 5 — Player e câmera

- criar `SohGameAccess`;
- implementar snapshots por versão;
- criar setters validados;
- processar comandos no thread de gameplay;
- invalidar o contexto durante transições.

### Fase 6 — Input e distribuição

- adicionar Raw Input/SDL;
- implementar mouse e teclado com respeito a menus e pausa;
- testar coexistência com ReShade, Steam Input e outros plugins;
- gerar pacote Release reproduzível no GitHub Actions.

## 18. Requisitos adicionais de robustez

Esta seção incorpora a revisão técnica do projeto e transforma seus pontos principais em requisitos explícitos para a implementação completa.

### 18.1 Prontidão do jogo e ciclo de vida

O bootstrap pode carregar o proxy imediatamente, mas não deve instalar scanner AOB, hooks ou acessar estruturas do SoH antes de o processo estar pronto. O `02_SoHHooks.dll` deve aguardar o módulo principal, a janela SDL, o subsistema de gameplay e a validação da versão. O hook de frame só deve ser ativado depois que o contexto de jogo for obtido com sucesso.

O desligamento deve ocorrer antes de `DLL_PROCESS_DETACH`: impedir novos eventos Lua, drenar ou descartar comandos, desregistrar callbacks, remover trampolines/MinHook, fechar logs, destruir o `sol::state` e chamar `SohPluginShutdown` em ordem reversa. O `DLL_PROCESS_DETACH` não deve executar trabalho pesado; deve ser apenas uma proteção final.

### 18.2 Modelo de threads

O `SohFrameEvent` deve ser publicado na thread de simulação/gameplay, nunca na thread de renderização ou de ImGui. Setters Lua e input devem inserir comandos em uma fila MPSC protegida por mutex, ou em uma fila lock-free devidamente testada. A fila é consumida exclusivamente na thread de gameplay.

Lua não deve executar callbacks concorrentes. A fila deve ter limite de capacidade, os callbacks devem ser removidos antes do `userdata` correspondente ser destruído e os produtores devem ser bloqueados durante o shutdown.

### 18.3 Barramento de serviços

Prefixos numéricos continuam úteis para a ordem inicial, mas não devem ser uma dependência funcional. O `CoreServices.dll` deve atuar como service locator e barramento pub/sub:

```text
CoreServices
    ├── registro de serviços e callbacks
    ├── on_frame / on_scene_load / on_input_poll
    ├── fila de comandos
    └── lifecycle e shutdown

SoHHooks        ── publica eventos
ScriptLoader    ── assina eventos
VanillaMouseKbd ── assina/publica input
```

Cada assinatura deve retornar um token invalidável, e o dispatch deve tolerar inscrição ou remoção durante a execução.

### 18.4 Identificação exata da build e ABI

Offsets e headers espelhados só podem ser ativados quando o executável corresponder exatamente ao manifesto suportado. O manifesto deve incluir SHA-256 de `soh.exe`, `PE TimeDateStamp`, tamanho da imagem, arquitetura, assinaturas e offsets:

```json
{
  "name": "soh-8.0.5",
  "sha256": "...",
  "pe_timestamp": "...",
  "image_size": "...",
  "pointer_size": 8,
  "signatures": {},
  "offsets": {}
}
```

Uma divergência deve impedir hooks e acesso às structs, mesmo que uma assinatura pareça coincidir. Os headers espelhados devem ficar isolados no `02_SoHHooks.dll`, usar tipos de largura fixa e validar ABI com `static_assert(sizeof(...))` e `static_assert(offsetof(...))`. `#pragma pack` só deve ser usado quando exigido pela ABI validada, com escopo local e `push/pop`.

### 18.5 Estado de UI e composição de input

O snapshot do host deve incluir estado explícito de interface:

```cpp
struct SohUiState {
    bool gameplay_active;
    bool cursor_captured;
    bool paused;
    bool dialog_open;
    bool inventory_open;
    bool imgui_wants_mouse;
    bool imgui_wants_keyboard;
};
```

O plugin de mouse só deve capturar o cursor e aplicar deltas de câmera quando o gameplay estiver ativo e nenhuma UI tiver prioridade. Ao entrar em pausa, inventário, diálogo ou ImGui, o cursor deve ser liberado e os deltas não devem mover a câmera.

Input externo deve ser composto, nunca sobrescrito: flags devem ser combinadas, eixos devem seguir uma política documentada de soma/clamp/prioridade e cada plugin deve preservar contribuições físicas e de outros plugins quando não houver override explícito.

### 18.6 Observabilidade

Além de `OutputDebugStringW`, o host deve manter `./logs/soh-mod-loader.log`. Cada linha deve conter timestamp, severidade (`INFO`, `WARN` ou `ERROR`) e origem do plugin. O logger precisa ser thread-safe, limitar o tamanho do arquivo e evitar bloqueio de disco na thread de gameplay.

### 18.7 Sandbox do Lua

`package.path` deve apontar somente para `./scripts/` e diretórios permitidos. `package.cpath` deve ficar vazio ou restrito a módulos aprovados; `require` não deve carregar DLLs arbitrárias fora da área autorizada. `io`, `os` e `debug` permanecem desabilitados por padrão.

Deve existir um limite opcional de instruções por callback usando `lua_sethook`, interrompendo loops infinitos com erro controlado. Operações nativas longas não devem depender desse limite; elas devem ser assíncronas ou enfileiradas.

## 19. Conclusão

O modloader é um sistema de bootstrap externo: `version.dll` entra no processo, preserva a API legítima do Windows e carrega plugins independentes. A lógica do jogo deve permanecer fora da proxy, em módulos especializados.

A integração Lua segura depende de três princípios:

1. Lua manipula valores, snapshots e comandos, nunca ponteiros crus;
2. apenas uma camada C++ conhece offsets e estruturas internas do SoH;
3. todas as escritas são validadas e aplicadas no thread correto do jogo.

A base atual é suficiente para avançar com segurança para o `CoreServices`, o hook de frame e o primeiro `ScriptLoader`, mas ainda não deve ser apresentada como um modloader funcional para acessar o player ou a câmera. Essa funcionalidade só estará pronta após a resolução de endereços e a validação contra uma release específica do Ship of Harkinian.
