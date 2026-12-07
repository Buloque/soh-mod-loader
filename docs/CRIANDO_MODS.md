# Como criar um mod para o SoH Mod Loader

Um mod é uma DLL x64 do Windows que o loader carrega dentro do processo do `soh.exe`.

## O que o loader faz

1. O Windows carrega o `version.dll` da pasta do jogo. Ele repassa as funções para o `version.dll` verdadeiro do
   `System32`, então o jogo não percebe diferença.
2. Antes de o código do jogo começar a rodar (no ponto de entrada do `soh.exe`), o loader procura:
   - `plugins\*.dll`, em ordem alfabética;
   - depois, as DLLs dentro de `plugins\` de cada `mods\*.zip`, com os zips em ordem alfabética.
3. Para cada DLL, chama `SohPluginInitialize`. Se a função não existir, devolver `false` ou lançar uma exceção
   estruturada (SEH), a DLL é descarregada e o jogo segue.

## O que o loader **não** faz

- Não dá acesso a funções ou estruturas do jogo: não há API de jogador, câmera, itens ou menus.
- Não executa Lua. `scripts/autorun/example.lua` é só um marcador para o futuro.
- Não lê `mod.json`.
- Não chama `SohPluginShutdown`. Os plugins ficam carregados até o processo terminar.

## A API (versão 1)

[`include/soh_plugin_api.h`](../include/soh_plugin_api.h):

| Item | Para que serve |
| --- | --- |
| `SOH_PLUGIN_API_VERSION` | Versão da API. Recuse o carregamento se for diferente da que você compilou. |
| `context->api_version` | Versão da API do loader em execução. |
| `context->game_directory` | Pasta do `soh.exe`. |
| `context->plugin_directory` | Pasta onde está a sua DLL. |
| `context->log(texto)` | Envia uma linha para o depurador (veja com o DebugView). |
| `SohPluginInitialize(context)` | Obrigatória. Devolva `true` para continuar carregado. |

## Seu primeiro mod

`MeuMod.cpp`:

```cpp
#include <windows.h>

#include <string>

#include "soh_plugin_api.h"

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    if (!context || context->api_version != SOH_PLUGIN_API_VERSION || !context->log) {
        return false;
    }
    // Os ponteiros do contexto só valem durante esta chamada: copie o que for usar depois.
    const std::wstring gameDirectory = context->game_directory;
    context->log((L"MeuMod carregado em " + gameDirectory).c_str());
    return true;
}

extern "C" __declspec(dllexport) void SohPluginShutdown() {
}
```

`CMakeLists.txt` (coloque o `soh_plugin_api.h` na pasta `include/`):

```cmake
cmake_minimum_required(VERSION 3.20)
project(MeuMod CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
add_library(50_MeuMod SHARED MeuMod.cpp)
target_include_directories(50_MeuMod PRIVATE include)
```

Compilar:

```powershell
cmake -S . -B build -A x64
```

```powershell
cmake --build build --config Release
```

Instalar: copie `build\Release\50_MeuMod.dll` para `plugins\` na pasta do jogo.

Para distribuir como pacote, monte um zip com esta estrutura e peça para o jogador colocar em `mods\`:

```text
meu-mod.zip
└── plugins/
    └── 50_MeuMod.dll
```

## Mostrar o nome do mod no menu do jogo

Com o [Vanilla Mouse/Keyboard](https://github.com/Buloque/vanilla-mouse-keyboard) instalado, o menu do jogo
(Esc > Settings > General > About) mostra **MOD LOADED:** e o nome de cada mod que se registrou. Para entrar na lista,
acrescente o nome à variável de ambiente `SOH_MODLOADER_MODS`, separando os nomes por `;`, dentro do
`SohPluginInitialize`:

```cpp
wchar_t atual[1024] = {};
GetEnvironmentVariableW(L"SOH_MODLOADER_MODS", atual, 1024);

std::wstring nomes = atual;
if (!nomes.empty()) {
    nomes += L";";
}
nomes += L"Meu Mod";

SetEnvironmentVariableW(L"SOH_MODLOADER_MODS", nomes.c_str());
```

- **Acrescente, não substitua**, senão você apaga o nome dos outros mods.
- **Use nomes sem acento**, porque o texto pode sair quebrado no menu.
- **Quem desenha a lista é o Vanilla Mouse/Keyboard, não o loader.** Sem ele, nada aparece no menu, e o seu mod
  funciona do mesmo jeito.
- **Nada fica gravado.** A lista é montada de novo a cada abertura: um mod removido some dela.

## Dicas

- **Prefixo numérico no nome** (`10_`, `50_`) define a ordem de carregamento.
- **O jogo ainda não começou** quando `SohPluginInitialize` roda: não há janela nem objetos do jogo. É o momento
  certo para instalar desvios de funções. Volte logo, porque o jogo espera. Se precisar da janela, crie sua própria
  thread e espere por ela.
- **Não trabalhe no `DllMain`.** Use `SohPluginInitialize`.
- **Ver os logs:** abra o [DebugView](https://learn.microsoft.com/sysinternals/downloads/debugview) antes do jogo e
  procure `[SoHModLoader]`. O loader não grava arquivo de log: se quiser um, grave o seu.
- **Proteja-se de versões erradas.** Se o mod depende de um `soh.exe` específico, confira `TimeDateStamp` e
  `SizeOfImage` do cabeçalho PE e devolva `false` quando não baterem. O jogo abre normal em vez de travar.
- **Pasta com acentos:** a extração de zips em `mods\` não é confiável em caminhos com caracteres fora do ASCII.
- **Zips são extraídos de novo a cada abertura**, para `.soh-mod-loader\packages\`. Se a sua DLL precisa funcionar com
  duas cópias do jogo abertas ao mesmo tempo, distribua em `plugins\`, não em zip.
- **Assets** (texturas, modelos, textos) não precisam de plugin: o Ship já carrega `.o2r` da pasta `mods\`.
- **Nunca distribua** ROM, `oot.o2r` ou `soh.o2r`.

## Mods que mudam o código do jogo

Como não há API de jogo, uma mudança grande (controles, menus, câmera) precisa desviar funções do próprio `soh.exe`.
O [Vanilla Mouse/Keyboard](https://github.com/Buloque/vanilla-mouse-keyboard/tree/main/dll) faz isso só com uma DLL:

1. O release oficial do Ship traz `debug\soh.pdb`, com o endereço de cada função do `soh.exe`.
2. Os arquivos que o mod altera são compilados sem otimização de programa inteiro e ligados a esses endereços.
3. No `SohPluginInitialize`, a DLL confere a versão do `soh.exe`, coloca o código novo na memória e escreve um salto no
   começo de cada função alterada. O arquivo do jogo no disco não muda.

Cuidados que essa técnica pede:

- **Uma DLL vale para um único `soh.exe`.** A cada versão do Ship é preciso gerar de novo.
- **Funções embutidas pelo compilador** não têm um começo para desviar: desvie quem as chama.
- **Variáveis do jogo** devem continuar sendo as do jogo, não cópias suas.
- **Não mude o tamanho de estruturas** que o jogo aloca.
- **Não distribua** o `.pdb`, o `soh.exe` ou arquivos de assets do jogo.
