# Pacote de mod ZIP

O loader aceita arquivos `.zip` em `mods/`.

Estrutura mínima:

```text
meu-mod.zip
├── mod.json                 (opcional nesta versão)
├── plugins/
│   └── 01_MeuMod.dll
└── scripts/
    └── autorun/
        └── meu-script.lua
```

Instalação:

```text
Pasta_do_SoH/
├── version.dll
├── mods/
│   └── meu-mod.zip
└── plugins/                 (opcional; formato legado continua aceito)
```

No início do jogo, cada ZIP é:

1. ordenado alfabeticamente pelo nome;
2. extraído para `.soh-mod-loader/packages/`;
3. validado contra caminhos absolutos e componentes `..` (Zip Slip);
4. varrido em `plugins/`;
5. carregado após os plugins diretos, na ordem determinística.

O cache é recriado a cada inicialização para evitar executar DLLs antigas depois que um pacote for substituído. Não coloque executáveis ou DLLs fora de `plugins/` esperando que sejam carregados automaticamente.
