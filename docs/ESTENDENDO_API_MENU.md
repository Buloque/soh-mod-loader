# Estendendo a API do menu

Para quem quer um controle que o [`soh_menu_api.h`](../include/soh_menu_api.h) ainda não tem. Quem só vai **usar** os
controles que existem não precisa disto: veja [Criando mods](CRIANDO_MODS.md).

A mudança é no loader (`version.dll`), não no seu mod. O loader chama funções que já existem dentro do `soh.exe`, então
cada controle novo precisa do endereço dessa função **em cada jogo suportado**.

## O que você precisa

- Este repositório, Visual Studio com C++ e CMake, e Python 3.
- Para cada jogo, o `soh.exe` e o `soh.pdb` **da mesma compilação**:

| Jogo | Onde está o `soh.pdb` |
| --- | --- |
| Ship of Harkinian 9.3.2 oficial | `debug\soh.pdb`, na pasta do jogo |
| Ocarina Story Co-op v1.0.5 | Não vem no zip. Está no artefato `soh-windows` do GitHub Actions de `cranebeaker/ocarina-coop`, commit `7b912675` (o GitHub apaga esse artefato em 2027-01-31) |

Não distribua `soh.exe` nem `soh.pdb`, nem os coloque no repositório.

## Regras

1. **Só acrescente no fim** do `struct SohMenuApi`. Mudar a ordem quebra os mods já compilados.
2. O mod confere `SOH_MENU_HAS(api, campo)` antes de chamar um campo novo. Não aumente `SOH_MENU_API_VERSION`.
3. Um controle só pode agir dentro da função de desenho (`g_drawing`) e deve recusar ponteiro nulo.
4. Acrescente o endereço dos **dois** jogos. Um endereço faltando vira zero e o jogo quebra ao usar o controle.

## Exemplo completo: uma linha separadora

Os passos abaixo acrescentam `separator()`, que desenha uma linha horizontal (`ImGui::Separator`).

### 1. Ache o endereço nos dois jogos

```powershell
python tools\find_symbols.py "C:\Jogos\SoH932\soh.exe" "C:\Jogos\SoH932\debug\soh.pdb" "?Separator@ImGui@@YAXXZ"
```

```powershell
python tools\find_symbols.py "C:\Simbolos\coop\soh.exe" "C:\Simbolos\coop\debug\soh.pdb" "?Separator@ImGui@@YAXXZ"
```

Troque os caminhos pelos seus. A primeira linha da saída identifica o jogo e tem de ser igual à do `kBuilds` em
`src\menu_tabs.cpp`; se não for, o `soh.pdb` é de outra compilação. Saída esperada:

| Jogo | `time_date_stamp` | Endereço de `Separator` |
| --- | --- | --- |
| 9.3.2 | `0x6B160C01` | `0x0100C850` |
| Co-op 1.0.5 | `0x6AE85AC8` | `0x017E3560` |

Para procurar outra função, passe um pedaço do nome (`?ColorEdit3@ImGui@@`). Para funções em C, use `=` na frente
(`=CVarSave`). Se aparecer mais de um resultado, o nome longo mostra os tipos dos parâmetros; escolha o que combina com
a declaração em `imgui.h`. Se não aparecer nenhum, a função não existe naquele `soh.exe` e não dá para usá-la.

### 2. Declare no header

Em `include\soh_menu_api.h`, **depois do último campo** do `struct SohMenuApi`:

```cpp
    // Added after image: test SOH_MENU_HAS(api, separator) before calling it.

    // A horizontal line. Only inside a draw function.
    void (*separator)(void);
```

### 3. Guarde o endereço de cada jogo

Em `src\menu_tabs.cpp`, no fim do `struct Build`:

```cpp
    std::uint32_t separator;
```

Em `kBuilds`, acrescente o número como **último valor** de cada jogo. No 9.3.2 o bloco passa a terminar assim:

```cpp
      0x01004E90u, 0x012EEAD0u, 0x00DE7A70u, 0x012EAC00u, 0x00DE1AF0u,
      0x0100C850u },
```

E no Co-op:

```cpp
      0x017DBAA0u, 0x01B3D7B8u, 0x016A4F90u, 0x01B391D8u, 0x0169F090u,
      0x017E3560u },
```

### 4. Diga o tipo da função do jogo

No fim do `struct Game`:

```cpp
    void (*separator)();
```

A assinatura tem de ser a mesma da função do jogo. Cuidados:

- `const ImVec2&` continua referência: não troque por valor.
- Uma função que **devolve** `ImVec2` recebe um ponteiro para o resultado (veja `get_cursor_screen_pos`).
- Um método de classe (`ImDrawList::AddLine`) recebe o objeto como primeiro parâmetro (veja `add_rect_filled`).

### 5. Escreva a função da API

Junto das outras `Api...`:

```cpp
void ApiSeparator() {
    if (g_drawing) {
        g_game.separator();
    }
}
```

Em `kApi`, acrescente como último item:

```cpp
    &ApiCanvas,         &ApiImage,
    &ApiSeparator,
```

### 6. Ligue o endereço

Em `InstallMenuTabs`, junto dos outros `Bind`:

```cpp
    Bind(g_game.separator, base, build.separator);
```

### 7. Compile e teste

```powershell
cmake -S . -B build -A x64
```

```powershell
cmake --build build --config Release
```

```powershell
cmake --build build --config Release --target menu_tabs_test
```

```powershell
.\build\Release\menu_tabs_test.exe
```

O `version.dll` novo fica em `build\package\`. Num mod, copie o `soh_menu_api.h` novo e chame:

```cpp
    if (SOH_MENU_HAS(gMenu, separator)) {
        gMenu->separator();
    }
```

Teste numa **cópia** de cada jogo: abra a página, confira o controle, feche e reabra o menu e saia do jogo. Os testes
automáticos não conferem os endereços; só o jogo confere.

## Quando não é só chamar uma função

- **Valor que o jogador muda** (um deslizante com vírgula, uma cor): devolva `1` quando mudar, como `ApiSliderInt`.
- **Imagens:** `image` também precisa do renderizador do jogo, que só existe com o jogo aberto. Veja `WatchFrames` e
  `ApiImage` em `src\menu_tabs.cpp`: o loader descobre o renderizador no começo de cada quadro, em Direct3D 11 e OpenGL.
- **Jogo novo ou atualizado:** é uma entrada a mais em `kBuilds`, com todos os endereços e os bytes iniciais das duas
  funções desviadas (`AddMenuNetwork` e `ConsoleVariable::Save`). A ferramenta mostra os 16 primeiros bytes; o desvio
  precisa de instruções inteiras, sem endereço relativo, então confira num desmontador. Um `soh.exe` desconhecido não
  quebra: o loader só deixa de oferecer o menu.
