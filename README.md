# SoH Mod Loader — projeto inicial

Esqueleto mínimo para um mod loader externo do Ship of Harkinian no Windows x64. Ele contém:

- `version.dll`: proxy que inicia um worker thread fora do `DllMain`, carrega a DLL real de `System32` e procura plugins em `./plugins/`;
- `plugins/00_HelloWorld.dll`: plugin de teste com a API C estável `SohPluginInitialize`;
- `plugins/01_VisibleNotification.dll`: overlay de notificação DX11 e input-probe observador;
- `plugins/03_VanillaMouseKeyboard.dll`: esqueleto do port externo, atualmente limitado a fingerprint da build e descoberta de assinaturas em modo somente leitura;
- `include/soh_plugin_api.h`: contrato inicial entre o loader e os plugins;
- `scripts/autorun/example.lua`: placeholder para a futura integração Lua/sol2.

## Requisitos

- Windows x64;
- Visual Studio 2022 com o workload **Desktop development with C++**;
- CMake 3.21 ou mais recente;
- uma cópia do `soh.exe` para o teste de integração.

## Compilar

No **Developer Command Prompt for VS 2022**:

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

O layout de pacote será criado em `build/package/`:

```text
build/package/
├── version.dll
├── plugins/
│   └── 00_HelloWorld.dll
└── scripts/autorun/example.lua
```

## Testar com o SoH

1. Faça backup do diretório do jogo.
2. Copie `build/package/version.dll` para a pasta que contém `soh.exe`.
3. Copie `build/package/plugins/` e `build/package/scripts/` para a mesma pasta.
4. Inicie o jogo normalmente.
5. Verifique a saída de **DebugView** ou de um depurador: o loader deve registrar que carregou `System32\\version.dll` e `00_HelloWorld.dll`.

O loader não intercepta ainda nenhuma função de gameplay do SoH. O plugin de notificação intercepta as apresentações OpenGL/WGL e DirectX 11 sem exigir recompilar o jogo; para o teste atual, somente o caminho DX11 deve ser usado.

### Input-probe experimental

O mesmo plugin inclui um `input-probe` somente observador. Na primeira chamada de `Present`, ele identifica a janela real informada pela swap chain DX11, registra título/classe/`HWND`, instala uma subclassificação temporária do `WndProc` e sempre encaminha a mensagem ao procedimento original. Ele registra `WM_KEYDOWN/UP`, `WM_SYSKEYDOWN/UP`, `WM_CHAR`, movimento e botões do mouse, roda, foco, `WM_ACTIVATEAPP`, `WM_SIZE` e `WM_DPICHANGED`. A cada frame também faz polling limitado de `GetAsyncKeyState` para mouse, modificadores, WASD, espaço, Escape e Enter.

O probe não consome mensagens, não injeta botões virtuais, não acessa `PlayState` e não altera menus ou gameplay. Os registros incluem a resolução do cliente, resolução do backbuffer, escala física/lógica, DPI e se a janela está em primeiro plano. O objetivo é validar a entrada dentro do processo antes do port do `vanilla-mouse-keyboard`.

Quando o swap chain DirectX 11 usa `DXGI_FORMAT_R8G8B8A8_UNORM` (28), o plugin usa um fallback nativo D3D11: ele obtém o device/context do swap chain, cria um render-target view, shaders mínimos e desenha uma HUD azul persistente no canto superior direito antes de `Present`. A HUD contém texto bitmap de teste, botão `TEST/ON`, slider percentual e contador de frames para debug. O painel pode ser arrastado pelo corpo para mudar de posição; um clique sem movimento alterna entre o tamanho compacto e o expandido; a alça clara no canto inferior esquerdo permite redimensionamento manual mantendo a âncora direita e o topo estáveis. A interação converte pixels lógicos do mouse para a resolução física do backbuffer e a restauração inclui todos os render targets do contexto. Os recursos ligados ao backbuffer são liberados após cada `Present`, e o redimensionamento da janela foi validado sem crash. Sobreposições que também fazem hook inline do mesmo `Present` ainda podem conflitar conforme a ordem de instalação. Em formatos compatíveis, o caminho D2D continua sendo usado quando sua criação funciona. O caminho OpenGL/WGL permanece experimental e não faz parte do teste atual.

## Relatório técnico

O funcionamento completo, o fluxo de inicialização, o chainloader, a integração planejada com Lua/sol2, a exposição segura de player/câmera, os riscos e o roteiro de implementação estão descritos em [`docs/RELATORIO_ARQUITETURA.md`](docs/RELATORIO_ARQUITETURA.md).

## Pacotes ZIP de mods

Além de `plugins/*.dll`, o loader aceita pacotes em `mods/*.zip`. O ZIP deve conter uma pasta `plugins/` e pode conter
`scripts/`, assets e um `mod.json` opcional:

```text
mods/meu-mod.zip
├── plugins/
│   └── 01_MeuMod.dll
└── scripts/
    └── autorun/meu-script.lua
```

Os pacotes são processados em ordem alfabética, extraídos para `.soh-mod-loader/packages/` e validados contra caminhos
absolutos e componentes `..` antes da extração. O cache é recriado no início de cada execução. O formato detalhado está
em [`mod-package.example/README.md`](mod-package.example/README.md).

O workflow [`Build Mod Loader Package`](.github/workflows/build-loader-package.yml) gera um ZIP instalável chamado
`soh-mod-loader-windows-x64.zip`. Ele pode ser executado manualmente pela aba **Actions** ou automaticamente após
alterações no loader.

## Contrato de plugin

Um plugin deve exportar:

```cpp
extern "C" __declspec(dllexport)
bool SohPluginInitialize(const SohPluginContext* context);
```

A inicialização ocorre em uma thread criada pelo proxy, depois do retorno de `DllMain`. Plugins são carregados em ordem alfabética pelo nome do arquivo. O contexto atual oferece a versão da API, os diretórios do jogo/plugin e uma função de log para `OutputDebugStringW`.

## Observações de segurança e compatibilidade

- Não coloque inicialização pesada em `DllMain`.
- Este esqueleto mantém os plugins carregados até o encerramento do processo; isso evita descarregamento inseguro durante `DLL_PROCESS_DETACH`.
- A DLL real é carregada por caminho absoluto usando `LOAD_LIBRARY_SEARCH_SYSTEM32`, evitando recursão do proxy.
- A ABI dos structs do jogo ainda não faz parte da API; não use ponteiros internos do SoH neste estágio.
