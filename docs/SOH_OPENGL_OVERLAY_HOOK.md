# Hook OpenGL in-process sem recompilar o SoH

A variante atual de `01_VisibleNotification.dll` usa `wglSwapBuffers` em vez de criar uma janela overlay separada.

## Fluxo

```text
version.dll dentro do processo do SoH
  ↓
01_VisibleNotification.dll
  ↓
IAT de módulos que importam opengl32.dll
  ↓
HookedWglSwapBuffers()
  ↓
OpenGL imediato: painel + texto
  ↓
função original wglSwapBuffers()
```

O plugin percorre as tabelas de importação dos módulos carregados para alcançar também o SDL/OpenGL, que pode ser o módulo que efetivamente importa `wglSwapBuffers`.

## Segurança operacional

- o plugin não usa offsets do SoH;
- não altera `PlayState`, `Player` ou estruturas internas;
- usa `g_inside_hook` para impedir recursão;
- salva/restaura atributos e matrizes OpenGL;
- se o símbolo não existir, retorna `false` na inicialização e não fecha o jogo;
- a notificação expira após aproximadamente dez segundos.

## Compatibilidade

O plugin também possui um caminho independente para DirectX 11: ele descobre `IDXGISwapChain::Present` (índice 8) através de um swap chain dummy oculto e compõe com Direct2D/DirectWrite no backbuffer real. O caminho OpenGL/WGL e seu watcher de módulos tardios permanecem ativos; Vulkan não é suportado.

O desenho usa display lists `wglUseFontBitmapsW` e o pipeline imediato, por isso é um protótipo de validação, não ainda uma camada geral de ImGui.
