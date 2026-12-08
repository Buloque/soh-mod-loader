# Notificações: guia completo

Seu mod pode mostrar as notificações do próprio Ship of Harkinian, as caixinhas no canto da tela que o botão de teste
de **Settings > Notifications** produz. Você não precisa de endereços do jogo nem de desenhar nada.

- [O que precisa](#o-que-precisa)
- [Mod completo, do zero](#mod-completo-do-zero)
- [A notificação, campo por campo](#a-notificação-campo-por-campo)
- [Quando e de onde chamar](#quando-e-de-onde-chamar)
- [O que o jogador controla](#o-que-o-jogador-controla)
- [Problemas comuns](#problemas-comuns)
- [Limites](#limites)
- [Como funciona por dentro](#como-funciona-por-dentro)

## O que precisa

- SoH Mod Loader **1.3.0 ou mais novo** (o `version.dll` ao lado do `soh.exe`).
- Ship of Harkinian 9.3.2 oficial ou Ocarina Story Co-op v1.0.5. A mesma DLL do seu mod serve nos dois.
- Para compilar: Visual Studio 2022 com **Desenvolvimento para desktop com C++** e CMake 3.21 ou mais novo.

## Mod completo, do zero

Este mod, chamado **Meu Aviso**, mostra uma notificação quando o jogo abre (dá para desligar no menu), outra quando
você aperta **F8** e outra por um botão no menu Esc.

### 1. Monte a pasta

```text
MeuAviso\
├── CMakeLists.txt
├── MeuAviso.cpp
└── include\
    ├── soh_plugin_api.h
    └── soh_menu_api.h
```

Os dois arquivos de `include\` são os da pasta [`include/`](../include/) deste repositório. Copie os da mesma versão do
loader que você usa, ou mais antigos.

### 2. `MeuAviso.cpp`

```cpp
#include <atomic>
#include <cstdint>
#include <cstdio>

#include "soh_menu_api.h"
#include "soh_plugin_api.h"

namespace {

const SohMenuApi* gApi = nullptr;
std::atomic<int> gApertos{ 0 };

// Um lugar só para montar as notificações do mod, com o mesmo nome e as mesmas cores.
void Avisar(const char* mensagem, const char* detalhe = nullptr, float segundos = 0.0f) {
    SohNotification aviso;
    SohNotificationInit(&aviso); // sempre primeiro
    aviso.prefix = "Meu Aviso:";
    aviso.message = mensagem;
    aviso.suffix = detalhe;
    aviso.prefix_color = 0xFF00C0FF; // 0xAABBGGRR: laranja
    aviso.seconds = segundos;        // 0 = a duração que o jogador escolheu
    gApi->notify(&aviso);
}

// Roda quando os valores salvos já podem ser lidos, antes do primeiro quadro.
void AoComecar(void*) {
    if (gApi->get_int("MeuAviso", "AoAbrir", 1)) {
        Avisar("carregado", "(aperte F8)");
    }
}

// A página no menu Esc.
void Desenhar(void*) {
    int aoAbrir = gApi->get_int("MeuAviso", "AoAbrir", 1);
    if (gApi->checkbox("Avisar quando o jogo abrir", &aoAbrir)) {
        gApi->set_int("MeuAviso", "AoAbrir", aoAbrir);
    }
    if (gApi->button("Testar notificacao")) {
        Avisar("teste pelo menu", nullptr, 5.0f);
    }
}

// Uma thread do mod que vigia a tecla F8. Notificar daqui é permitido.
DWORD WINAPI VigiarTecla(void*) {
    bool estavaApertada = false;
    for (;;) {
        Sleep(30);
        DWORD processo = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &processo);
        const bool apertada = processo == GetCurrentProcessId() && (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
        if (apertada && !estavaApertada) { // uma vez por aperto, não a cada volta
            char vezes[32];
            std::snprintf(vezes, sizeof(vezes), "(%d)", ++gApertos);
            Avisar("F8 apertado", vezes, 3.0f);
        }
        estavaApertada = apertada;
    }
}

} // namespace

extern "C" __declspec(dllexport) std::uint32_t SohPluginApiVersion() {
    return SOH_PLUGIN_API_VERSION;
}

extern "C" __declspec(dllexport) bool SohPluginInitialize(const SohPluginContext* contexto) {
    gApi = SohGetMenuApi();
    if (!gApi || !SOH_MENU_HAS(gApi, notify)) {
        contexto->log(L"MeuAviso: precisa do SoH Mod Loader 1.3.0 e de um jogo conhecido.");
        return true; // o mod fica sem notificações, sem derrubar nada
    }
    gApi->add_page("Meu Aviso", "Opcoes", &Desenhar, nullptr);
    gApi->on_ready(&AoComecar, nullptr);
    if (HANDLE thread = CreateThread(nullptr, 0, &VigiarTecla, nullptr, 0, nullptr)) {
        CloseHandle(thread);
    }
    return true;
}
```

### 3. `CMakeLists.txt`

```cmake
cmake_minimum_required(VERSION 3.21)
project(MeuAviso CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
add_library(50_MeuAviso SHARED MeuAviso.cpp)
target_include_directories(50_MeuAviso PRIVATE include)
```

### 4. Compile

Dentro da pasta `MeuAviso`:

```powershell
cmake -S . -B build -A x64
```

```powershell
cmake --build build --config Release
```

### 5. Instale e teste

1. Feche o jogo.
2. Copie `build\Release\50_MeuAviso.dll` para `plugins\`, na pasta do jogo.
3. Abra o jogo. A notificação **Meu Aviso: carregado (aperte F8)** aparece no canto.
4. Aperte **F8**: aparece **Meu Aviso: F8 apertado (1)**.
5. Aperte Esc > **Meu Aviso** > **Testar notificacao** e feche o menu.

Para remover, apague a DLL de `plugins\`.

## A notificação, campo por campo

Preencha um `SohNotification` e entregue para `notify`. **Chame `SohNotificationInit` antes**: ele zera os campos e
informa o tamanho; sem isso a notificação é recusada.

| Campo | O que é | Se ficar zerado |
| --- | --- | --- |
| `prefix` | Primeiro texto (costuma ser o nome do mod) | Não aparece |
| `message` | Texto do meio | Não aparece |
| `suffix` | Texto do fim | Não aparece |
| `prefix_color`, `message_color`, `suffix_color` | Cor de cada texto | Azulado, cinza e avermelhado, as cores do jogo |
| `seconds` | Tempo na tela | A duração de **Settings > Notifications** |
| `mute` | `1` mostra sem som | Toca o som das notificações |

Pelo menos um dos três textos precisa existir. Os textos são copiados na hora, então podem estar em variáveis
temporárias. Use texto sem acento: acentos não foram testados.

As cores são `0xAABBGGRR`, ou seja, **a ordem é opacidade, azul, verde, vermelho**, ao contrário do costume da web:

| Cor | Valor |
| --- | --- |
| Branco | `0xFFFFFFFF` |
| Vermelho | `0xFF0000FF` |
| Verde | `0xFF00FF00` |
| Azul | `0xFFFF0000` |
| Amarelo | `0xFF00FFFF` |
| Laranja | `0xFF00C0FF` |

`notify` devolve `1` quando aceita e `0` quando recusa.

## Quando e de onde chamar

- **De qualquer lugar e de qualquer thread:** do `SohPluginInitialize`, do `on_ready`, de uma função de desenho do
  menu, de um gancho no jogo ou de uma thread sua. O loader guarda o aviso e o entrega ao jogo no começo do próximo
  quadro.
- **Nunca do `DllMain`.**
- **Avise quando algo acontece, não enquanto acontece.** Chamar a cada quadro enche a tela e depois é recusado (no
  máximo 32 esperando). Guarde o estado anterior e avise só na mudança, como a tecla F8 do exemplo.
- As **outras** funções da API (controles e valores salvos) não podem ser chamadas de outra thread. Se a sua thread
  depende de uma opção salva, leia no `on_ready` e no controle, e guarde numa variável `std::atomic`.

## O que o jogador controla

Em **Esc > Settings > Notifications** o jogador escolhe a posição, o tamanho, a opacidade do fundo, a duração padrão e
se há som. Essas escolhas valem para as notificações do seu mod. Só `seconds` e `mute` passam por cima: `seconds`
diferente de zero fixa o tempo, e `mute` tira o som daquela notificação. Se o jogador silenciou tudo, não há som.

## Problemas comuns

| Sintoma | Causa provável |
| --- | --- |
| Nada aparece e o log diz `precisa do SoH Mod Loader 1.3.0` | `version.dll` antigo na pasta do jogo |
| `SohGetMenuApi()` devolve `NULL` | `soh.exe` de uma versão que o loader não conhece |
| `notify` devolve `0` | Faltou `SohNotificationInit`, os três textos estão vazios, ou há 32 esperando |
| O aviso de abertura não aparece | A opção salva está desligada, ou ele saiu antes de você olhar: use `seconds` maior |
| O texto passa da tela | O jogo não quebra linhas: escreva curto |
| Valor salvo sempre no padrão | Foi lido dentro do `SohPluginInitialize`; leia no `on_ready` |
| O mod não carrega | DLL fora de `plugins\`, ou de 32 bits: compile com `-A x64` |

As mensagens do loader e as do `contexto->log` não vão para um arquivo: saem no depurador do Windows. Para vê-las,
abra o **DebugView** (Sysinternals, da Microsoft) antes de abrir o jogo e procure `[SoHModLoader]`.

## Limites

- Cada texto é cortado em 255 bytes, e muito antes disso já não cabe na tela.
- Não há ícone de item.
- Não dá para apagar nem atualizar uma notificação já mostrada: envie outra.
- Não há aviso de clique: as notificações do jogo não são interativas.

## Como funciona por dentro

Para quem mantém o loader. O jogo tem `Notification::Emit(Notification::Options)`, que guarda a notificação numa lista
sem trava, a mesma que a interface percorre. Por isso o loader não a chama direto: `notify` copia o pedido para uma
fila protegida, e o começo de cada quadro do renderizador (Direct3D 11 ou OpenGL), na thread que desenha a interface,
esvazia a fila chamando `Emit`. Veja `QueueNotification` e `DeliverNotifications` em
[`src/menu_tabs.cpp`](../src/menu_tabs.cpp).

O endereço de `Emit` fica em `notification_emit`, em `kBuilds`. Para um jogo novo:

```powershell
python tools\find_symbols.py "C:\Jogos\SoH\soh.exe" "C:\Jogos\SoH\debug\soh.pdb" "?Emit@Notification@@"
```

Antes de usar o endereço, confira em `soh\soh\Notification\Notification.h`, no código daquela versão, que `Options` tem
os mesmos campos, na mesma ordem. Veja também [Estendendo a API do menu](ESTENDENDO_API_MENU.md).
