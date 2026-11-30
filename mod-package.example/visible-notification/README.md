# Visible Notification Test

Este pacote mostra uma notificação desenhada pela interface gráfica nativa do SoH quando a DLL do mod é carregada.

## Requisito do host

A versão precisa ser compilada a partir do fork `cranebeaker/ocarina-coop` com o adaptador `SohExternalModApi` deste projeto. O adaptador usa o sistema nativo `Notification::Emit`, enfileira a mensagem com segurança e a entrega no frame do jogo.

Com o SoH oficial ou com um build que não contenha o adaptador, o plugin não exibe uma caixa de diálogo alternativa: ele se desativa e registra que a ABI de UI está ausente.

## Conteúdo

- `plugins/01_VisibleNotification.dll`: plugin externo que procura `SohExternalModApi_Get` no executável do SoH e envia uma notificação.
- `scripts/autorun/visible_notification.lua`: script reservado para a futura ponte Lua.
- `mod.json`: metadados do pacote.

## Instalação

1. Compile o fork alvo com o patch `integration/ocarina-coop/0001-external-ui-notification.patch`.
2. Coloque `version.dll` e `plugins/` do loader na pasta do executável compilado.
3. Copie este ZIP para `mods/`:

```text
Pasta_do_SoH/
├── soh.exe
├── version.dll
└── mods/
    └── soh-visible-notification-mod.zip
```

4. Execute o jogo. A mensagem aparecerá no canto definido pelas configurações nativas de notificações do SoH e desaparecerá após alguns segundos.

O script Lua é incluído no pacote, mas ainda não é executado automaticamente porque a ponte Lua/Script Bridge ainda não foi implementada.
