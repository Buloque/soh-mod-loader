# Overlay visual externo sem recompilar o SoH

O plugin `01_VisibleNotification.dll` usa uma janela Win32 independente para mostrar uma notificação sobre o jogo.

## Fluxo

```text
version.dll
  ↓
plugin ZIP
  ↓
janela WS_EX_LAYERED / WS_EX_TRANSPARENT
  ↓
posição acompanhando a janela do SoH
```

O plugin não acessa `PlayState`, `Notification::Emit`, ImGui ou ponteiros internos do jogo. Por isso, funciona com o SoH oficial sem recompilar o executável.

## Comportamento

- encontra a maior janela visível pertencente ao processo do jogo;
- cria uma janela sem bordas com transparência global;
- usa `WS_EX_TRANSPARENT` e `WM_NCHITTEST = HTTRANSPARENT` para não consumir cliques;
- mantém a janela acima do jogo sem ativá-la;
- acompanha reposicionamento e minimização;
- oculta a mensagem após aproximadamente dez segundos;
- desenha o texto com GDI/Segoe UI.

## Limitações

Este overlay não é parte do renderizador interno do SoH. Ele pode ficar temporariamente desalinhado em configurações com múltiplas telas, DPI muito alto, modo exclusivo ou jogos em tela cheia que não aceitem janelas sobrepostas.

A implementação foi escolhida como primeira opção sem recompilação porque não depende de DirectX 11, OpenGL ou Vulkan. Um hook de `Present` pode ser adicionado posteriormente para oferecer composição dentro do frame, mas exigirá um adaptador específico por backend e versão.
