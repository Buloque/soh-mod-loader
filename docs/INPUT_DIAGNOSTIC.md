# 02_InputDiagnostic.dll

Plugin experimental de diagnóstico para o loader externo do Ship of Harkinian. Ele observa a janela principal obtida de `IDXGISwapChain::GetDesc().OutputWindow` e registra eventos Win32, mas **não injeta, consome ou transforma input do jogo**.

## O que é registrado

- `WM_KEYDOWN`/`WM_SYSKEYDOWN`, `WM_KEYUP`/`WM_SYSKEYUP`: VK, scan code, repetição e bit extended.
- `WM_CHAR`/`WM_SYSCHAR`: codepoint e contagem de repetição.
- `WM_MOUSEMOVE`: coordenadas de cliente e máscara de botões.
- `WM_LBUTTON*`, `WM_RBUTTON*`, `WM_MBUTTON*`, `WM_MOUSEWHEEL` e `WM_MOUSEHWHEEL`.
- `WM_SETFOCUS`, `WM_KILLFOCUS`, `WM_CAPTURECHANGED` e `WM_CANCELMODE`.
- `WM_DPICHANGED`: DPI X/Y e retângulo sugerido pelo Windows.
- `WM_SIZE`, `WM_WINDOWPOSCHANGED`, `WM_DISPLAYCHANGE`, `WM_ENTERSIZEMOVE` e `WM_EXITSIZEMOVE`, para correlacionar resize, fullscreen e troca de monitor.
- `WM_INPUT`: tamanho do pacote e conteúdo decodificado em `raw_input_mouse`, `raw_input_keyboard`, `raw_input_hid` ou `raw_input_other`, sem injetar o conteúdo.
- Estado periódico de foreground/foco, tamanho cliente/janela, DPI da janela, DPI do sistema e percentual de scaling.
- `session_summary` no encerramento, com contadores de teclado, caracteres, movimento/cliques, roda e raw input.
- Descoberta da janela, troca de `HWND` e instalação/remoção segura dos hooks.
- `window_candidate_rejected` para janelas minimizadas ou com área cliente `0×0`.
- O probe também rejeita janelas auxiliares menores que 320×200, candidatos que não estão em primeiro plano durante a seleção inicial e trocas para candidatos que não são a janela em primeiro plano. Isso evita alternância entre swap chains auxiliares.
- `stuck_key_candidate` quando uma tecla estava marcada como pressionada no momento de perda de foco, `WM_ACTIVATEAPP(FALSE)` ou shutdown.

## Saída

O arquivo é criado em:

```text
<game_directory>\logs\input-diagnostic\input-diagnostic.jsonl
```

Cada linha é um objeto JSON com `seq`, timestamp UTC, `event` e campos específicos. O formato JSONL permite correlacionar uma sessão com os testes de foco, resize, fullscreen e DPI sem exigir parser binário.

## Segurança e limites

- O plugin usa apenas a API pública do contrato `SohPluginContext` e hooks de janela/Present.
- Não acessa `PlayState`, `Player`, `Input`, Lua, offsets ou estruturas privadas do SoH.
- Não chama `PostMessage`, `SendInput`, `SetCursorPos` nem altera `WPARAM`/`LPARAM`.
- O `WndProc` original sempre é chamado depois do registro do evento.
- Em shutdown, o subclass e o trampoline são removidos.
- A janela só é subclassificada depois que `Present` informa `OutputWindow`; o carregamento continua bem-sucedido mesmo que DX11 esteja indisponível.

## Uso na matriz

1. Ative somente este plugin e reproduza um fluxo por vez: File Select, pausa, diálogo/loja e gameplay.
2. Para teclado, compare VK/scan code e `WM_CHAR` com as teclas enviadas.
3. Para perda de foco, procure a sequência `focus:false` e confirme que não há `mousebutton down` sem o `up` correspondente depois do retorno.
4. Para DPI/resize/fullscreen, compare `dpi_probe`, `wm_dpichanged`, `wm_size` e `wm_displaychange` antes/depois da mudança e os tamanhos de cliente.
5. Para raw input, confira `raw_input_mouse` e `raw_input_keyboard`, observando delta, flags, botões, scan code, VK e mensagem.
6. Para troca de janela, procure `window_detached`, `window_attached` e `window_candidate_rejected`. O port deve usar somente uma janela válida, com área cliente maior que zero.
7. Para foco, procure `stuck_key_candidate` depois de `focus:false`, `wm_activateapp_false` e `session_summary`.
8. Para não interferência, confirme que a quantidade e a ordem dos eventos são observacionais; o plugin não deve criar eventos adicionais.

O plugin é diagnóstico da camada Win32/DXGI. Ele não comprova que o port completo do vanilla-mouse-keyboard está integrado ao pipeline interno de input do SoH.
