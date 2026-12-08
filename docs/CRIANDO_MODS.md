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

- Não dá acesso a funções ou estruturas do jogo: não há API de jogador, câmera ou itens. Para o menu,
  veja [Criar uma aba no menu Esc](#criar-uma-aba-no-menu-esc).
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

## Criar uma aba no menu Esc

O loader monta as abas do seu mod no menu Esc. O seu mod não usa endereços do jogo, e a mesma DLL serve no Ship 9.3.2
oficial e no Ocarina Story Co-op v1.0.5. Precisa do loader **1.2.0 ou mais novo**.

### Passo a passo

**1. Monte a pasta do mod** com os dois headers deste repositório:

```text
MeuMenu\
├── CMakeLists.txt
├── MeuMenu.cpp
└── include\
    ├── soh_plugin_api.h
    └── soh_menu_api.h
```

**2. `MeuMenu.cpp`:**

```cpp
#include <cstdio>

#include "soh_menu_api.h"
#include "soh_plugin_api.h"

namespace {

// Nome do mod nos valores salvos: gMods.MeuMenu.<chave>
constexpr char kMod[] = "MeuMenu";

const SohMenuApi* gMenu = nullptr;

// O loader chama esta funcao a cada quadro enquanto a pagina esta na tela.
void DesenharOpcoes(void*) {
    int ligado = gMenu->get_int(kMod, "Ligado", 0);
    if (gMenu->checkbox("Ligado", &ligado)) {
        gMenu->set_int(kMod, "Ligado", ligado);
    }

    int velocidade = gMenu->get_int(kMod, "Velocidade", 50);
    if (gMenu->slider_int("Velocidade", &velocidade, 0, 100)) {
        gMenu->set_int(kMod, "Velocidade", velocidade);
    }

    int modo = gMenu->get_int(kMod, "Modo", 0);
    if (gMenu->combo("Modo", &modo, "Normal\0Dificil\0")) {
        gMenu->set_int(kMod, "Modo", modo);
    }

    char nome[32];
    std::snprintf(nome, sizeof(nome), "%s", gMenu->get_string(kMod, "Nome", ""));
    if (gMenu->input_text("Nome", nome, sizeof(nome))) {
        gMenu->set_string(kMod, "Nome", nome);
    }

    if (gMenu->button("Voltar ao padrao")) {
        gMenu->set_int(kMod, "Ligado", 0);
        gMenu->set_int(kMod, "Velocidade", 50);
        gMenu->set_int(kMod, "Modo", 0);
        gMenu->set_string(kMod, "Nome", "");
    }
    gMenu->text("Os valores ficam salvos.");
}

} // namespace

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    if (!context || context->api_version != SOH_PLUGIN_API_VERSION) {
        return false;
    }
    gMenu = SohGetMenuApi();
    if (gMenu) {
        gMenu->add_page("Meu Menu", "Opcoes", &DesenharOpcoes, nullptr);
    }
    return true; // sem menu, o resto do mod continua funcionando
}
```

**3. `CMakeLists.txt`:**

```cmake
cmake_minimum_required(VERSION 3.20)
project(MeuMenu CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
add_library(50_MeuMenu SHARED MeuMenu.cpp)
target_include_directories(50_MeuMenu PRIVATE include)
```

**4. Compile**, dentro da pasta `MeuMenu`:

```powershell
cmake -S . -B build -A x64
```

```powershell
cmake --build build --config Release
```

**5. Instale e teste:** copie `build\Release\50_MeuMenu.dll` para `plugins\` na pasta do jogo (com o `version.dll` do
loader ao lado do `soh.exe`), abra o jogo e aperte Esc. A aba **Meu Menu** aparece no topo, antes de **Dev Tools**.

Um exemplo maior está em [`plugins/04_MenuExample.cpp`](../plugins/04_MenuExample.cpp).

### Onde a página aparece

`add_page(aba, pagina, desenhar, dado)` cria a aba lateral `pagina` dentro da aba do topo `aba`. O `dado` é um ponteiro
seu, devolvido para a função de desenho.

| `aba` | Resultado |
| --- | --- |
| Um nome novo | Cria uma aba no topo. Dois mods podem usar a mesma, com páginas diferentes. |
| `Settings`, `Enhancements`, `Randomizer` ou `Network` | A página entra numa aba do jogo. |
| `Dev Tools` | Recusada. |

`add_page` devolve `0` e o motivo vai para o log quando:

- foi chamada fora do `SohPluginInitialize`;
- o nome está vazio ou passa de 32 caracteres;
- o jogo já tem uma página com esse nome naquela aba (no 9.3.2 ou no Co-op);
- outro mod já registrou o mesmo par de aba e página.

### Controles

Só funcionam dentro da função de desenho. Tirando o texto, cada um devolve `1` no quadro em que foi usado.

| Função | Controle |
| --- | --- |
| `text(texto)` | Texto |
| `checkbox(rotulo, &valor)` | Caixa de marcar (`0` ou `1`) |
| `slider_int(rotulo, &valor, minimo, maximo)` | Deslizante de números inteiros |
| `combo(rotulo, &indice, "Um\0Dois\0")` | Lista; cada item termina em `\0` |
| `button(rotulo)` | Botão |
| `input_text(rotulo, buffer, tamanho)` | Campo de texto |
| `canvas(largura, altura, fundo, pontos, cores, quantos)` | Quadro com triângulos preenchidos |
| `image(nome, rgba, largura, altura, revisao, largura_na_tela, altura_na_tela)` | Imagem sua |

O `canvas` é mais novo que os outros: confira `SOH_MENU_HAS(gMenu, canvas)` antes de chamar. Ele não devolve nada.
`pontos` tem 6 números por triângulo (x e y dos três cantos, a partir do canto superior esquerdo do quadro), `cores`
tem um valor `0xAABBGGRR` por triângulo, e eles são desenhados na ordem dada. O que passa da borda é cortado.

`image(nome, rgba, largura, altura, revisao, largura_na_tela, altura_na_tela)` mostra uma imagem sua (4 bytes por
ponto, linhas de cima para baixo). Confira `SOH_MENU_HAS(gMenu, image)`. Chame a cada quadro e aumente `revisao` quando
os pontos mudarem: só aí a imagem é enviada de novo. Comece o `nome` com o nome do seu mod. Se devolver `0`, nada foi
mostrado; desenhe outra coisa (com `canvas`, por exemplo).

Dois controles da mesma página precisam de rótulos diferentes. `"Nome##2"` aparece como `Nome`.

### Desenhar triângulos e imagens

Este mod é completo. Ele mostra um degradê que muda com um deslizante e, num loader que só tem o `canvas`, mostra um
triângulo no lugar. Troque o `MeuMenu.cpp` do passo a passo por este e compile do mesmo jeito.

```cpp
#include <cstdint>
#include <vector>

#include "soh_menu_api.h"
#include "soh_plugin_api.h"

namespace {

constexpr int kLado = 128; // pontos da imagem
const SohMenuApi* gMenu = nullptr;

std::vector<std::uint8_t> gPontos(kLado * kLado * 4); // vermelho, verde, azul, opacidade
std::uint32_t gRevisao = 0;
int gAzulDesenhado = -1;

void Pintar(int azul) {
    for (int y = 0; y < kLado; ++y) {
        for (int x = 0; x < kLado; ++x) {
            std::uint8_t* ponto = &gPontos[(y * kLado + x) * 4];
            ponto[0] = static_cast<std::uint8_t>(x * 2);
            ponto[1] = static_cast<std::uint8_t>(y * 2);
            ponto[2] = static_cast<std::uint8_t>(azul);
            ponto[3] = 255;
        }
    }
    gAzulDesenhado = azul;
    ++gRevisao; // avisa o loader de que a imagem mudou
}

void Desenhar(void*) {
    if (!SOH_MENU_HAS(gMenu, canvas)) {
        gMenu->text("Atualize o SoH Mod Loader.");
        return;
    }
    int azul = gMenu->get_int("MeuMenu", "Azul", 128);
    if (gMenu->slider_int("Azul", &azul, 0, 255)) {
        gMenu->set_int("MeuMenu", "Azul", azul);
    }
    if (SOH_MENU_HAS(gMenu, image)) {
        if (azul != gAzulDesenhado) {
            Pintar(azul);
        }
        // A imagem de 128 pontos é esticada para 256 na tela.
        if (gMenu->image("MeuMenu", gPontos.data(), kLado, kLado, gRevisao, 256.0f, 256.0f)) {
            return;
        }
    }
    // x e y dos três cantos; a cor é 0xAABBGGRR.
    const float cantos[] = { 128, 20, 236, 236, 20, 236 };
    const std::uint32_t cores[] = { 0xFF00C0FF };
    gMenu->canvas(256.0f, 256.0f, 0xFF202020, cantos, cores, 1);
}

} // namespace

extern "C" __declspec(dllexport) std::uint32_t SohPluginApiVersion() {
    return SOH_PLUGIN_API_VERSION;
}

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext*) {
    gMenu = SohGetMenuApi();
    if (gMenu) {
        gMenu->add_page("Meu Mod", "Desenho", &Desenhar, nullptr);
    }
    return true;
}
```

Falta um controle que a tabela não tem (uma cor, um número com vírgula)? Veja
[Estendendo a API do menu](ESTENDENDO_API_MENU.md).

### Valores salvos

- Ficam no `shipofharkinian.json`, em `gMods.<mod>.<chave>`. O loader grava o arquivo.
- `<mod>` e `<chave>` aceitam letras sem acento, números, `_` e `-`.
- Só podem ser lidos depois que o jogo começou: dentro do `SohPluginInitialize`, `get_int` devolve o valor padrão e
  `set_int` não faz nada. Para aplicar o valor salvo na abertura, use `on_ready`:

```cpp
void AoComecar(void*) {
    bool ligado = gMenu->get_int(kMod, "Ligado", 0) != 0;
    // aplique o valor aqui
}

// dentro do SohPluginInitialize, junto do add_page:
gMenu->on_ready(&AoComecar, nullptr);
```

- O texto devolvido por `get_string` só vale até a próxima chamada: copie.
- Se o seu mod usa os valores em outra thread, guarde uma cópia sua, atualizada no `on_ready` e quando o controle mudar.

### Limites

- A busca do menu encontra pelo nome da aba ou da página, não pelo nome do controle.
- Textos com acento não foram testados.
- Os controles têm a aparência padrão do ImGui, mais simples que a das opções do Ship.
- Em um `soh.exe` que o loader não conhece, `SohGetMenuApi()` devolve `NULL`.
- Se a função de desenho der erro (um ponteiro inválido, por exemplo), só aquela página é desligada até o jogo fechar.
  Um laço sem fim trava o jogo inteiro.
- Ao fechar o jogo com a sua aba do topo selecionada, ele reabre em **Settings**. Assim, remover o mod não quebra o menu.

## Mostrar notificações

O seu mod pode usar as notificações do próprio Ship, as mesmas do botão de teste em **Settings > Notifications**.
Precisa do loader **1.3.0 ou mais novo**, no Ship 9.3.2 oficial ou no Ocarina Story Co-op v1.0.5. A função está na
mesma API do menu (`soh_menu_api.h`), mas o seu mod não precisa ter menu para usá-la.

```cpp
#include "soh_menu_api.h"

void Avisar(const SohMenuApi* api) {
    if (!api || !SOH_MENU_HAS(api, notify)) {
        return; // loader antigo ou jogo desconhecido: o mod segue sem o aviso
    }
    SohNotification aviso;
    SohNotificationInit(&aviso);       // obrigatorio: zera e informa o tamanho
    aviso.prefix = "Meu Mod:";
    aviso.message = "ligado";
    aviso.suffix = nullptr;
    aviso.message_color = 0xFF00FFFF;  // 0xAABBGGRR: amarelo; 0 mantem a cor do jogo
    aviso.seconds = 5.0f;              // 0 usa a duracao escolhida pelo jogador
    aviso.mute = 0;                    // 1 mostra sem o som
    api->notify(&aviso);
}
```

Chame com `Avisar(SohGetMenuApi())`.

O [**guia completo de notificações**](NOTIFICACOES.md) tem um mod pronto do zero, todos os campos, cores, o que o jogador
controla e os problemas comuns.

- Pode chamar a qualquer momento e de qualquer thread, inclusive dentro do `SohPluginInitialize`: o loader mostra no
  próximo quadro do jogo. Não chame de dentro do `DllMain`.
- Os textos são copiados; cada um é cortado em 255 bytes. Escreva curto: o jogo não quebra a linha, e um texto longo sai da tela.
- Devolve `0` quando recusa: nenhum texto, 32 avisos já esperando, ou o jogo não permite.
- Posição, tamanho, duração padrão e silêncio são escolhas do jogador no menu do Ship e valem para o seu aviso.
- Não chame a cada quadro: avise quando algo acontecer.
- Ícones de itens ainda não são suportados.

## Mostrar o nome do mod no menu do jogo

O loader (1.1.0 ou mais recente) mostra no menu do jogo (Esc > Settings > General > About) **MOD LOADED:** e o nome
de cada mod que se registrou. Para entrar na lista,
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
- **Quem desenha a lista é o loader.** Não precisa de nenhum outro mod.
- **A lista só aparece no Ship 9.3.2 oficial e no Ocarina Story Co-op v1.0.5.** Em outro `soh.exe` o loader carrega os
  mods normalmente e não mexe no menu.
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

## Mudar o menu que já existe

Para criar abas e opções novas, use a [API de menu](#criar-uma-aba-no-menu-esc). Para colocar controles no meio de uma
tela do jogo ou mudar uma opção existente, há dois caminhos avançados:

| Caminho | Serve para | Onde o valor fica |
| --- | --- | --- |
| **A. Desenhar suas opções** com um desvio simples | Criar opções | Em um arquivo do seu mod |
| **B. Mudar o código do menu** (técnica acima) | Criar e mudar opções | No `shipofharkinian.json` |

### Caminho A: desenhar opções junto de uma que já existe

O jogo desenha as opções do menu uma a uma com `Ship::Menu::MenuDrawItem`. Desvie essa função, chame a original e,
quando a opção desenhada for a sua **âncora**, desenhe os seus controles chamando o ImGui do próprio `soh.exe`.

**1. Escolha uma âncora que passe por `MenuDrawItem`.** As opções registradas com `AddWidget` passam. Muitas telas
são desenhadas direto com `UIWidgets` e nunca passam por lá: é o caso de quase todo o editor de controles, inclusive
**Right Stick Aiming**. A âncora `gSettings.ImGuiScale` (**ImGui Menu Scaling**) é a última opção da primeira coluna de
Settings > General, nas duas versões da tabela, então a sua seção aparece no fim dessa coluna.

**2. Use a assinatura da sua versão.** Ela muda de um `soh.exe` para outro:

| | Ship 9.3.2 oficial | Ocarina Story Co-op v1.0.5 |
| --- | --- | --- |
| `TimeDateStamp` / `SizeOfImage` | `0x6B160C01` / `0x07E7D000` | `0x6AE85AC8` / `0x02CC5000` |
| `MenuDrawItem` recebe | `menu, widget, cor` | `menu, widget, largura, cor` |
| `MenuDrawItem` | `0x852600` | `0xEE9EB0` |
| `ImGui::SeparatorText` | `0x100CB50` | `0x17E3860` |
| `ImGui::Checkbox` | `0xFFE540` | `0x17D5260` |
| `ImGui::BeginCombo` | `0xFFC990` | `0x17D3340` |
| `ImGui::EndCombo` | `0x1004100` | `0x17DAF10` |
| `ImGui::Selectable` | `0x100C180` | `0x17E2E80` |
| Primeiros bytes de `MenuDrawItem` | `48 8B C4 53 56 57 41 54 41 55 41 56 41 57` | `44 89 4C 24 20 44 89 44 24 18 48 89 54 24 10` |

O último argumento é a **cor do tema**, não um indicador de busca: não filtre por ele. Para outra versão, tire os
endereços e a assinatura do `soh.pdb` do mesmo build. O release oficial do Ship traz `debug\soh.pdb`; o zip do Co-op
não traz (o artefato Windows do GitHub Actions do projeto traz, enquanto não expira).

**O loader também desvia `MenuDrawItem`**, para desenhar a lista de mods. Ele faz isso depois do
`SohPluginInitialize` de todos os plugins e encadeia no desvio que encontrar, então:

- **Instale o seu desvio dentro do `SohPluginInitialize`.** Mais tarde, os primeiros bytes já não são os originais.
- **Use o salto de 14 bytes do exemplo** (`FF 25 00 00 00 00` e o endereço). Com outro tipo de salto no começo da
  função, o loader não mexe nela e a lista não aparece.

**3. Exemplo completo** para o 9.3.2 oficial. Compile como no
primeiro mod:

```cpp
#include <windows.h>

#include <cstdint>
#include <cstring>

#include "soh_plugin_api.h"

namespace {

struct ImVec2 { float x, y; };

using MenuDrawItemFn = void (*)(void* menu, void* widget, int cor);
using SeparatorTextFn = void (*)(const char* texto);
using CheckboxFn = bool (*)(const char* rotulo, bool* valor);
using BeginComboFn = bool (*)(const char* rotulo, const char* atual, int flags);
using EndComboFn = void (*)();
// O ultimo argumento e uma referencia. Passar 0 no lugar derruba o jogo ao abrir a lista.
using SelectableFn = bool (*)(const char* rotulo, bool marcado, int flags, const ImVec2& tamanho);

constexpr uint8_t kPrologue[] = { 0x48, 0x8B, 0xC4, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57 };

uint8_t* gGame = nullptr;
MenuDrawItemFn gOriginal = nullptr;
bool gLigado = true;
int gModo = 0;

template <typename T> T Game(uintptr_t rva) {
    return reinterpret_cast<T>(gGame + rva);
}

void DesenharOpcoes() {
    Game<SeparatorTextFn>(0x100CB50)("Meu Mod");
    Game<CheckboxFn>(0xFFE540)("Ligar meu recurso##meumod", &gLigado);

    const char* modos[] = { "Segurar", "Alternar" };
    if (Game<BeginComboFn>(0xFFC990)("Modo##meumod", modos[gModo], 0)) {
        for (int i = 0; i < 2; i++) {
            if (Game<SelectableFn>(0x100C180)(modos[i], gModo == i, 0, ImVec2{ 0, 0 })) {
                gModo = i;
            }
        }
        Game<EndComboFn>(0x1004100)();
    }
    // Para manter os valores, grave-os em um arquivo do seu mod quando mudarem.
}

void MenuDrawItemDesviado(void* menu, void* widget, int cor) {
    gOriginal(menu, widget, cor);

    // O nome da variavel (CVar) da opcao fica no byte 0x20 do widget.
    const char* cvar = *reinterpret_cast<const char**>(static_cast<uint8_t*>(widget) + 0x20);
    if (cvar && std::strcmp(cvar, "gSettings.ImGuiScale") == 0) {
        DesenharOpcoes();
    }
}

// Salto absoluto de 14 bytes: jmp qword ptr [rip+0], seguido do endereco.
void EscreverSalto(uint8_t* onde, const void* destino) {
    const uint8_t jmp[] = { 0xFF, 0x25, 0, 0, 0, 0 };
    std::memcpy(onde, jmp, sizeof(jmp));
    std::memcpy(onde + sizeof(jmp), &destino, sizeof(destino));
}

bool Instalar() {
    gGame = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    const auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(gGame);
    const auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(gGame + dos->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != 0x6B160C01 || nt->OptionalHeader.SizeOfImage != 0x07E7D000) {
        return false;
    }

    uint8_t* alvo = gGame + 0x852600;
    if (std::memcmp(alvo, kPrologue, sizeof(kPrologue)) != 0) {
        return false; // outro mod ja desviou esta funcao
    }

    // Trampolim: os bytes originais e um salto de volta, para continuar chamando a funcao do jogo.
    auto* trampolim = static_cast<uint8_t*>(
        VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!trampolim) {
        return false;
    }
    std::memcpy(trampolim, alvo, sizeof(kPrologue));
    EscreverSalto(trampolim + sizeof(kPrologue), alvo + sizeof(kPrologue));
    gOriginal = reinterpret_cast<MenuDrawItemFn>(trampolim);

    DWORD antes = 0;
    if (!VirtualProtect(alvo, sizeof(kPrologue), PAGE_EXECUTE_READWRITE, &antes)) {
        return false;
    }
    EscreverSalto(alvo, reinterpret_cast<const void*>(&MenuDrawItemDesviado));
    VirtualProtect(alvo, sizeof(kPrologue), antes, &antes);
    FlushInstructionCache(GetCurrentProcess(), alvo, sizeof(kPrologue));
    return true;
}

} // namespace

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* context) {
    return context && context->api_version == SOH_PLUGIN_API_VERSION && Instalar();
}
```

**Se nada aparecer**, grave um log em cada passo e confira nesta ordem:

1. A versão e os primeiros bytes bateram e o desvio foi instalado?
2. `MenuDrawItemDesviado` é chamada quando o menu está aberto?
3. O nome da âncora aparece entre os `cvar` recebidos? Se não aparecer, aquela tela não usa `MenuDrawItem`.

**Limites:** só um mod pode desviar `MenuDrawItem` com esta receita (o segundo encontra os bytes mudados e desiste), e
os controles saem sem o estilo próprio das opções do Ship.

### Caminho B: mudar o código do menu

Para opções com a aparência do menu, busca e valor salvo pelo jogo, ou para alterar uma opção existente, mude o código
do menu com a técnica da seção anterior. No código do Ship, uma opção é criada assim:

```cpp
{
    WidgetPath path = { "Settings", "Controls", SECTION_COLUMN_2 };

    AddWidget(path, "Meu Mod", WIDGET_SEPARATOR_TEXT);
    AddWidget(path, "Ligar meu recurso", WIDGET_CVAR_CHECKBOX)
        .CVar(CVAR_SETTING("MeuMod.Ligado"))
        .Options(CheckboxOptions().Tooltip("O que essa opcao faz."));
}
```

O seu código lê o valor com `CVarGetInteger(CVAR_SETTING("MeuMod.Ligado"), 0)`. Para virar um mod em DLL:

1. Coloque o bloco, com as chaves, **no final de uma função de menu que já existe** (neste exemplo,
   `SohMenu::AddMenuSettings`, em `SohMenuSettings.cpp`), no código do Ship da mesma versão do seu `soh.exe`. A aba de
   destino precisa já ter sido criada nesse ponto.
2. Gere a DLL ligada ao `soh.pdb`, como na pasta
   [`dll/`](https://github.com/Buloque/vanilla-mouse-keyboard/tree/main/dll) do Vanilla Mouse/Keyboard.

Cuidados:

- **Essa ferramenta foi feita para o Vanilla Mouse/Keyboard.** Para outro mod, o `build.py` e o `plugin\plugin.cpp`
  precisam ser adaptados.
- **Dois mods não podem substituir a mesma função**, porque um anula o outro. O Vanilla Mouse/Keyboard já substitui
  `SohMenu::AddMenuSettings`, que monta **todo o menu Settings** (inclusive o do exemplo acima), além de funções do
  editor de controles. Para conviver com ele, use outra função de menu ou o caminho A.
