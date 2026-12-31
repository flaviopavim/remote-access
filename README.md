# Ponte

Acesso remoto próprio para Windows, em C++, num único `Ponte.exe`. O mesmo programa é controlado e controla.

## Instalar

Rode `build\PonteSetup.exe` nos dois computadores. Ele instala só para o seu usuário e pede permissão de administrador apenas para liberar o firewall. O programa não é assinado: se o Windows SmartScreen avisar, clique em **Mais informações** e **Executar assim mesmo**.

Para remover: Configurações do Windows, Aplicativos, Ponte.

## Usar na mesma rede

1. Abra a Ponte nos dois computadores.
2. No que vai controlar, dê duplo clique no outro em "Na sua rede". **Não pede senha.**

**Criar atalho** (com um computador selecionado na lista) põe na área de trabalho um ícone que abre já conectado. Se o computador não aparecer na lista, confira se a rede está marcada como **privada** no Windows.

## Usar pela internet

1. Envie `server/signal.php` para uma pasta do seu site (PHP com permissão de escrita nela). Use `https`.
2. Abra o endereço no navegador: deve aparecer `OK signal`.
3. Nos dois computadores, cole o endereço em "Pela internet" e clique em **Salvar**.
4. Conecte com o ID e a senha (pela internet ela é obrigatória). Para o atalho funcionar pela internet, digite a senha antes de criá-lo.

O `signal.php` só apresenta um computador ao outro. Vídeo, teclado e arquivos vão direto entre eles, cifrados.

## Na janela de acesso

| Ação | Como |
|---|---|
| Enviar arquivos | arraste para a janela ou use **Enviar arquivo** (vão para Downloads) |
| Baixar ou enviar para uma pasta | **Arquivos remotos** |
| Outro monitor | **Trocar monitor** |
| Tela cheia | botão ou `Ctrl+Alt+Enter` (o mesmo atalho sai) |
| Copiar e colar texto | automático nos dois sentidos |

Quem está sendo acessado envia arquivos arrastando para a janela principal.

Fechar ou minimizar a janela principal deixa a Ponte na bandeja, perto do relógio, e ela continua aceitando acesso. Para encerrar, clique no ícone com o botão direito e escolha **Sair**.

A conexão cai quando você fecha a janela de acesso. Se a rede falhar, ela reconecta sozinha enquanto estiver aberta.

## Segurança

- **Na rede local não há senha:** qualquer aparelho na mesma rede com a Ponte pode controlar o computador e ler seus arquivos. Para exigir senha, acrescente `senha_na_rede=1` ao `config.ini` e reabra o programa.
- Pela internet a senha autentica os dois lados; após 5 erros o host recusa por 1 minuto. Ela tem 6 caracteres: quem controlar o seu site ou interceptar a conexão tem chance real de descobri-la.
- Quem tem acesso controla o computador e lê e grava seus arquivos. A senha fica em texto no `config.ini` e nos atalhos criados com ela.
- Tráfego cifrado com ECDH P-256 e AES-256-GCM. Não passou por auditoria de segurança.

## Limitações

- Só Windows 10/11.
- Não controla a tela de login, a tela bloqueada nem o aviso de administrador (UAC). Programas abertos como administrador só obedecem se a Ponte também for.
- Sem áudio.
- Pastas não são transferidas, e uma transferência interrompida precisa ser refeita.
- Pela internet, algumas redes (CGNAT restritivo, firewall corporativo) impedem a conexão direta. Não há servidor de retransmissão.
- Inicia com o Windows (dá para desligar no menu da bandeja), mas só depois do login.

## Compilar

Requer o Visual Studio Build Tools 2022 com C++. Feche o programa e rode:

```powershell
.\build.bat
```

| Arquivo | Conteúdo |
|---|---|
| `src/main.cpp` | janela principal |
| `src/viewer.h` / `src/host.h` | quem acessa / quem é acessado |
| `src/video.h` | captura, H.264 e desenho |
| `src/net.h`, `src/lan.h`, `src/crypto.h` | rede, busca local e criptografia |
| `src/session.h` | arquivos e área de transferência |
| `src/ui.h` | cores e botões |
| `server/signal.php` | ponto de encontro pela internet |
| `setup/` | instalador |
| `assets/ponte.ico` | ícone |

Para depurar, veja o `ponte.log` ao lado do programa.
