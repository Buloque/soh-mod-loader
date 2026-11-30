# Visible Notification Test — OpenGL/DirectX 11 in-process overlay

Este pacote instala hooks dentro do processo do SoH e desenha uma notificação diretamente no frame antes da apresentação. Há suporte para OpenGL/WGL (`wglSwapBuffers`) e DirectX 11 (`IDXGISwapChain::Present`).

## Como funciona

- o plugin é carregado pelo `version.dll` dentro do processo do jogo;
- localiza `opengl32.dll` e `wglSwapBuffers`;
- percorre as tabelas de importação dos módulos já carregados, incluindo o backend SDL/OpenGL;
- substitui as entradas de `wglSwapBuffers` por um trampoline do plugin;
- desenha um painel e texto usando o contexto OpenGL atual;
- chama a função original para apresentar o frame.

No caminho DirectX 11, o plugin cria um swap chain dummy oculto apenas para localizar `Present` e instala um trampoline x64 no endereço da implementação. Em formatos compatíveis, o painel usa Direct2D/DirectWrite sobre o backbuffer DXGI real. Para `DXGI_FORMAT_R8G8B8A8_UNORM` (28), usa um fallback nativo D3D11 com `ID3D11RenderTargetView`, shaders mínimos compilados por `D3DCompile` e um vertex buffer dinâmico.

Essa versão não cria uma janela Win32 separada e não exige recompilar o SoH. Esta build de diagnóstico mantém o painel visível continuamente para confirmar se o hook está entrando nos frames. No DirectX 11, o painel azul contém texto bitmap de teste, um botão, um slider e informações de debug. Clique sem mover no corpo para alternar entre o tamanho compacto e o expandido; arraste o corpo para reposicioná-lo; arraste a alça clara no canto inferior esquerdo para redimensioná-lo dentro dos limites da janela. O botão alterna entre `TEST` e `ON`, e o slider mostra seu percentual. A posição do mouse é convertida para a resolução física do backbuffer, inclusive com DPI scaling. Os recursos ligados ao backbuffer são liberados após cada `Present`, permitindo redimensionar a janela sem crash, e todos os render targets do contexto são restaurados para coexistir melhor com outras sobreposições. O caminho OpenGL permanece experimental e não faz parte deste teste.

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

4. Execute o jogo usando o backend DirectX 11. O teste atual é somente para DX11; o caminho OpenGL permanece experimental.

O painel azul deve permanecer dentro do frame do jogo, no canto superior direito, enquanto o hook estiver ativo. Clique sem mover para alternar seu tamanho. Arraste o corpo para movê-lo e a alça clara no canto inferior esquerdo para redimensioná-lo; durante esse redimensionamento, a âncora direita e o topo permanecem estáveis.

### Outras sobreposições

Sobreposições que também fazem hook inline do mesmo `IDXGISwapChain::Present` podem ser incompatíveis dependendo da ordem em que os hooks são instalados. O mod restaura o estado D3D11 e todos os render targets conhecidos, mas não consegue controlar uma sobreposição que substitua o mesmo prólogo da função depois dele. Para diagnosticar esse caso, teste primeiro somente com este mod e depois reative a outra sobreposição.

## Input-probe e log de diagnóstico

Esta versão também contém um probe experimental de entrada. Ele é instalado dentro da janela real do jogo quando o primeiro `Present` DX11 é interceptado. O probe apenas observa e registra: não bloqueia mensagens, não injeta comandos e não modifica o estado do SoH.

Para executar o primeiro teste:

1. Inicie o SoH somente com este mod e backend DX11.
2. Aguarde o painel aparecer.
3. Mova o mouse sobre a janela, clique os botões, use a roda, pressione e solte `W`, `A`, `S`, `D`, `Space`, `Esc`, `Enter`, `Shift` e `Ctrl`.
4. Faça `Alt-Tab` para outra janela e retorne.
5. Redimensione a janela, teste tela cheia e, se possível, altere a escala do Windows.
6. Feche o jogo normalmente e envie o arquivo de log completo.

O teste deve ser repetido, nesta ordem, no título, File Select, pausa, gameplay, diálogo, loja e tela da ocarina. Nesta etapa não se espera que o mouse controle esses menus; estamos somente confirmando quais eventos chegam à janela e como as coordenadas se relacionam ao backbuffer.

Depois de executar o jogo, abra:

```text
Pasta_do_SoH\logs\visible-notification\soh-visible-notification.log
```

Envie esse arquivo completo para verificar se o plugin foi carregado, se a swap chain DX11 foi criada, se algum `Present` foi interceptado e quais mensagens de input/foco foram observadas. Procure linhas com `INPUT_PROBE`. O arquivo é atualizado durante a execução e pode ser copiado depois de fechar o jogo. Se o loader não fornecer o diretório do jogo, o fallback continua sendo `%TEMP%\soh-visible-notification.log`.

## Compatibilidade e segurança

- esta build usa o caminho DirectX 11 para o painel interativo; o caminho OpenGL/WGL continua experimental e não é recomendado neste teste;
- se `wglSwapBuffers` não for encontrado, o plugin se desativa sem fechar o jogo;
- se DirectX 11 não estiver disponível, o hook OpenGL continua funcionando sem alteração;
- o hook mantém uma guarda contra recursão;
- estados básicos do OpenGL são salvos e restaurados, mas esse caminho ainda não está validado no SoH;
- o plugin não acessa `PlayState`, `Player` ou offsets internos do SoH.

O script Lua é incluído no pacote, mas ainda não é executado automaticamente porque a ponte Lua/Script Bridge ainda não foi implementada.
