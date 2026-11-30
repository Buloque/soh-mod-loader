# Visible Notification Test — overlay externo

Este pacote mostra uma notificação visual sobre a janela do SoH sem recompilar o executável do jogo.

## Como funciona

O plugin cria uma pequena janela Win32 sem borda, sempre no topo, transparente a cliques e posicionada sobre a janela principal do SoH. A janela acompanha a posição do jogo e desaparece após alguns segundos.

Esta versão não usa a ABI `SohExternalModApi` e não depende de `Notification::Emit` ou de uma build modificada do SoH.

## Conteúdo

- `plugins/01_VisibleNotification.dll`: plugin que cria o overlay externo.
- `scripts/autorun/visible_notification.lua`: script reservado para a futura ponte Lua.
- `mod.json`: metadados do pacote.

## Instalação

1. Instale o pacote base do SoH Mod Loader ao lado de `soh.exe`.
2. Crie a pasta `mods`, se necessário.
3. Copie este ZIP para `mods/`:

```text
Pasta_do_SoH/
├── soh.exe
├── version.dll
├── plugins/
│   └── 00_HelloWorld.dll
└── mods/
    └── soh-visible-notification-mod.zip
```

4. Execute o jogo.

Uma caixa azul com a mensagem `Mod externo carregado com sucesso` aparecerá sobre o canto superior direito da janela do SoH por aproximadamente 10 segundos.

O overlay não recebe cliques nem rouba o foco do jogo. Ele acompanha a janela enquanto ela estiver visível e é ocultado quando o jogo é minimizado.

O script Lua é incluído no pacote, mas ainda não é executado automaticamente porque a ponte Lua/Script Bridge ainda não foi implementada.

## Limitação

Este é um overlay Win32 independente, não um widget desenhado no renderizador interno do SoH. Ele foi escolhido para funcionar sem recompilar o jogo e sem depender do backend gráfico específico.
