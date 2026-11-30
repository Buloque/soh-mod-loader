# Visible Notification Test — OpenGL in-process overlay

Este pacote instala um hook de `wglSwapBuffers` dentro do processo do SoH e desenha uma notificação diretamente no frame OpenGL antes da apresentação.

## Como funciona

- o plugin é carregado pelo `version.dll` dentro do processo do jogo;
- localiza `opengl32.dll` e `wglSwapBuffers`;
- percorre as tabelas de importação dos módulos já carregados, incluindo o backend SDL/OpenGL;
- substitui as entradas de `wglSwapBuffers` por um trampoline do plugin;
- desenha um painel e texto usando o contexto OpenGL atual;
- chama a função original para apresentar o frame.

Essa versão não cria uma janela Win32 separada e não exige recompilar o SoH.

## Conteúdo

- `plugins/01_VisibleNotification.dll`: hook OpenGL e desenho da notificação.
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
└── mods/
    └── soh-visible-notification-mod.zip
```

4. Execute o jogo usando o backend OpenGL.

A mensagem `Mod externo carregado com sucesso` aparecerá dentro do frame do jogo, no canto superior direito, por aproximadamente 10 segundos.

## Compatibilidade e segurança

- esta build é específica para o caminho OpenGL/WGL;
- se `wglSwapBuffers` não for encontrado, o plugin se desativa sem fechar o jogo;
- o hook mantém uma guarda contra recursão;
- estados básicos do OpenGL são salvos e restaurados;
- o plugin não acessa `PlayState`, `Player` ou offsets internos do SoH.

O script Lua é incluído no pacote, mas ainda não é executado automaticamente porque a ponte Lua/Script Bridge ainda não foi implementada.
