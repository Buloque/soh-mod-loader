<p align="center">
  <img src="docs/images/icon.png" width="128" alt="Ícone do SoH Mod Loader">
</p>

<h1 align="center">SoH Mod Loader</h1>

<p align="center">Carregador de plugins para o Ship of Harkinian no Windows x64.</p>

Um `version.dll` colocado ao lado do `soh.exe` carrega as DLLs de `plugins\` e os pacotes `mods\*.zip`. O `soh.exe`
não é alterado.

No menu do jogo, **Esc > Settings > General > About** mostra **MOD LOADED:** e o nome dos mods carregados. Isso
funciona no Ship of Harkinian 9.3.2 oficial e no Ocarina Story Co-op v1.0.5; em outras versões os mods carregam do
mesmo jeito, só sem a lista. Se você usa o Vanilla Mouse/Keyboard, não precisa dele para ver a lista.

Os mods também podem mostrar as notificações do próprio jogo e criar abas e páginas próprias no menu Esc, com controles, valores salvos e imagens, nas mesmas
duas versões do jogo.

## Instalar

1. Baixe o zip na página de [Releases](https://github.com/Buloque/soh-mod-loader/releases/latest).
2. Feche o jogo e extraia o zip na pasta onde fica o `soh.exe`.
3. Coloque os mods em `plugins\` ou `mods\`, conforme as instruções de cada um.
4. Abra o `soh.exe` normalmente.

Para remover, apague o `version.dll`.

Precisa do [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe). Antivírus podem
desconfiar de um `version.dll` fora do Windows; o código está em [`src/`](src/).

## Mods para o loader

| Mod | O que faz | Versões do Ship |
| --- | --- | --- |
| [Vanilla Mouse/Keyboard](https://github.com/Buloque/vanilla-mouse-keyboard) | Mouse e teclado no jogo inteiro: câmera, mira, menus, inventário, nome do save e ocarina | 9.3.2 oficial e Ocarina Story Co-op v1.0.5 (um zip para cada) |
| [LinkSprint](https://github.com/Buloque/soh-link-sprint) | Corrida no Shift (customizável) com aumento de velocidade, FOV dinâmico (desativado em cenas pré-renderizadas) e hot-reload via INI | SoH-Dewey-Charlie-Win64, OcarinaStoryCoop v1.0.5 |
| [Assignable Boots](https://github.com/Buloque/soh-assignable-boots) | Botas de Ferro e Botas de Voo nos botões C: o botão calça e descalça, o HUD mostra em cinza quando não calçada, e aceita arrastar com o Vanilla Mouse/Keyboard | 9.3.2 oficial e Ocarina Story Co-op v1.0.5 (um zip para cada) |

Fez um mod? Abra uma issue com o link.

## Criar um mod

[**Guia: como criar um mod**](docs/CRIANDO_MODS.md): a API, um exemplo completo, funções disponíveis, limites e dicas.

[Guia de notificações](docs/NOTIFICACOES.md): mostrar os avisos do próprio jogo, com um mod pronto do zero.

[Estendendo a API do menu](docs/ESTENDENDO_API_MENU.md): como acrescentar um controle que ainda não existe.

## Compilar o loader

Com Visual Studio 2022 (carga **Desenvolvimento para desktop com C++**) e CMake 3.21 ou mais recente:

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
```

```powershell
cmake --build build --config Release
```

O resultado fica em `build\package\`. Os plugins que saem junto são exemplos e diagnósticos; não fazem parte do
release.

## Documentos de desenvolvimento

- [Arquitetura e plano](docs/RELATORIO_ARQUITETURA.md)
- [Formato dos pacotes zip](mod-package.example/README.md)

Projeto independente, sem vínculo com a Nintendo ou com a equipe do Ship of Harkinian. Não inclui nenhum arquivo do
jogo.
