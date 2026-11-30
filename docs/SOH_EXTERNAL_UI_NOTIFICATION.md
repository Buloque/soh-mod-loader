# Notificação na interface gráfica nativa do SoH

## Objetivo

O plugin `01_VisibleNotification.dll` não desenha ImGui diretamente e não abre mais uma `MessageBox`. Ele procura a função exportada `SohExternalModApi_Get` no executável do jogo e envia uma mensagem para o sistema nativo `Notification::Emit` do SoH.

O fluxo é:

```text
plugin externo
  ↓ GetProcAddress(soh.exe, "SohExternalModApi_Get")
SohExternalModApi::emit_notification()
  ↓ fila protegida por mutex
GameInteractor_ExecuteOnGameFrameUpdate()
  ↓ thread principal do jogo
Notification::Emit()
  ↓
ImGui/Fast3dGui nativo do SoH
```

A fila evita chamar a UI a partir da thread de bootstrap do `version.dll`.

## Aplicar ao fork-alvo

O patch foi criado contra o commit fixado do fork:

```text
cranebeaker/ocarina-coop
7b912675f2e0627fb5c9a7e4a5ae937e574160f1
```

No checkout do fork:

```bash
git checkout 7b912675f2e0627fb5c9a7e4a5ae937e574160f1
git apply integration/ocarina-coop/0001-external-ui-notification.patch
```

O patch adiciona:

- `soh/soh/ExternalMods/SohExternalModApi.h`;
- `soh/soh/ExternalMods/SohExternalModApi.cpp`;
- processamento da fila no início de `OnGameFrameUpdate`.

O CMake do fork usa `GLOB_RECURSE` para `soh/*.cpp` e inclui os novos arquivos automaticamente.

## ABI

A API exposta pelo executável é versionada e limitada:

```cpp
extern "C" int SohExternalModApi_Get(
    uint32_t requestedVersion,
    uint32_t requestedSize,
    SohExternalModApi* outApi);
```

A versão inicial expõe apenas:

- `is_ready()`;
- `emit_notification()`.

O texto é limitado a 512 bytes, a duração é limitada entre 1 e 60 segundos e a chamada externa não acessa ponteiros de `PlayState`, `Player` ou `Camera`.

## Build e teste

1. Compile o fork do SoH com o patch aplicado em Windows x64.
2. Compile o `soh-mod-loader` e instale `version.dll`.
3. Coloque `soh-visible-notification-mod.zip` em `mods/`.
4. Execute o SoH compilado.
5. A mensagem deve aparecer no canto configurado para as notificações nativas do jogo.

Se o SoH não exportar `SohExternalModApi_Get`, o plugin se desativa sem abrir popup e registra a incompatibilidade no log do loader.

## Limitação

O patch é específico do fork e commit acima. Um SoH oficial ou outro commit precisa de uma implementação equivalente da ABI; o plugin não deve usar offsets ou símbolos especulativos para tentar desenhar a UI.
