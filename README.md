# LED Web Control

Controle uma fita de LEDs RGB endereçável (WS2812B / NeoPixel) pelo navegador, com um único arquivo `.ino` para **ESP32-C3**: sem aplicativo, sem nuvem e sem servidor externo. A própria placa hospeda a página de controle.

![Plataforma](https://img.shields.io/badge/plataforma-ESP32--C3-blue)
![IDE](https://img.shields.io/badge/IDE-Arduino-00979D)
![LEDs](https://img.shields.io/badge/LEDs-WS2812B%20%2F%20NeoPixel-green)
![Licença](https://img.shields.io/badge/licen%C3%A7a-GPLv3-blue)

Criado por **Igor Isaias Banlian**, com a ajuda do **Claude Sonnet 5.5**. Licença: [GNU GPL v3](#licença).

## Sumário

- [Visão geral](#visão-geral)
- [Funcionalidades](#funcionalidades)
- [Hardware necessário](#hardware-necessário)
- [Ligações (fiação)](#ligações-fiação)
- [Bibliotecas e configuração da IDE](#bibliotecas-e-configuração-da-ide)
- [Instalação e primeiro uso](#instalação-e-primeiro-uso)
- [O que você pode mudar pela interface web](#o-que-você-pode-mudar-pela-interface-web)
- [O que você pode mudar editando o código](#o-que-você-pode-mudar-editando-o-código)
- [Atualização pela rede (OTA)](#atualização-pela-rede-ota)
- [Segurança](#segurança)
- [Limitações](#limitações)
- [Solução de problemas](#solução-de-problemas)
- [Para desenvolvedores](#para-desenvolvedores)
- [Estrutura do repositório](#estrutura-do-repositório)
- [Autoria](#autoria)
- [Licença](#licença)
- [Créditos](#créditos)

## Visão geral

O ESP32-C3 cria a sua própria rede Wi-Fi e também pode se conectar à rede da sua casa. Você abre uma página no celular ou no computador e controla a fita em tempo real: cor, brilho, velocidade, 19 efeitos (12 animados e 7 que reagem à música), quantidade de LEDs e até o pino de dados da fita.

Tudo é configurável sem regravar a placa: a rede Wi-Fi, o login, a quantidade de LEDs, o pino de dados e a potência do rádio. As opções que exigem edição do código (como o perfil da placa, o botão físico e os limites de brilho) ficam concentradas em uma seção no topo do arquivo.

Como funciona, em resumo:

- A página é entregue pelo servidor HTTP da placa (porta `80`).
- Os comandos viajam em tempo real por WebSocket (porta `81`).
- Para os efeitos musicais, o **navegador** analisa o som e envia à placa apenas níveis de volume e de frequência. O áudio em si não sai do aparelho.
- Os ajustes ficam salvos na memória flash da placa e voltam depois de desligar.

## Funcionalidades

### Controle da fita

- Liga e desliga, escolha de cor (seletor livre e 7 cores prontas), brilho e velocidade dos efeitos.
- Brilho com curva de gama: cada passo do slider parece o mesmo aumento. Em 1% a fita já acende, e em 0% apaga de verdade.
- Em brilho baixo, as cores fixas usam *dithering* (alternância entre níveis vizinhos) para manter a cor correta.
- Velocidade em escala exponencial, de 6 a 150 passos por segundo.
- Botão físico opcional para ligar e desligar (por padrão usa o botão BOOT da placa).
- Mais de um aparelho pode ter a página aberta: uma mudança feita em um aparece nos outros.

### Quantidade de LEDs e pino de dados

- Você escolhe pela página quantos LEDs a fita tem (de 1 a 512 por padrão). Todos os efeitos se adaptam ao comprimento: uma varredura leva o mesmo tempo numa fita curta ou longa, e caudas, faíscas e ondas acompanham o tamanho. A placa confere a memória livre antes de criar a fita e só aceita o que cabe: a página oferece o máximo possível naquele momento e avisa se um pedido for recusado.
- Você escolhe pela página em qual pino da placa está o fio de dados. Ao aplicar, a placa reinicia sozinha e a página reconecta em alguns segundos.

### Efeitos

Efeitos animados (a cor escolhida vale onde indicado):

| # | Efeito | Descrição | Usa a cor escolhida |
|---|--------|-----------|---------------------|
| 0 | Cor sólida | A fita inteira na cor escolhida | Sim |
| 1 | Arco-íris | Cores distribuídas pelo comprimento, deslizando (o sentido do movimento e a ordem das cores são escolhidos por `RAINBOW_REVERSE` e `RAINBOW_REVERSE_COLORS`) | Não |
| 2 | Respirar | O brilho sobe e desce suavemente | Sim |
| 3 | Perseguir | Um cometa com cauda percorre a fita | Sim |
| 4 | Cintilar | Pontos acendem ao acaso e se apagam aos poucos | Sim |
| 5 | Varredura | A fita se preenche e depois se apaga | Sim |
| 6 | Fogo | Simulação de chama | Não |
| 7 | Meteoro | Um ponto com cauda que se apaga de forma irregular | Sim |
| 8 | Scanner | Um ponto vai e volta, deixando rastro | Sim |
| 9 | Fogos de artifício | Um foguete sobe e explode em faíscas coloridas | Não |
| 10 | Nascer do sol | Do vermelho escuro ao branco quente; o slider de velocidade define a duração, de 60 minutos a 1 minuto | Não |
| 11 | Giroflex da polícia | Imita um giroflex em régua: a metade do começo da fita dá 3 piscadas vermelhas, depois a metade do fim dá 3 piscadas azuis, e assim por diante. O slider de velocidade muda o ritmo | Não (é sempre vermelho e azul) |

> [!CAUTION]
> O Giroflex pisca rápido: cerca de 3 a 4 vezes por segundo no meio do slider de velocidade e até 18 vezes por segundo no máximo. Luzes piscando podem provocar crises em pessoas com epilepsia fotossensível. Avise quem estiver por perto e, na dúvida, use velocidade e brilho baixos.

Efeitos que reagem à música (precisam do áudio capturado pela página):

| # | Efeito | Descrição | Usa a cor escolhida |
|---|--------|-----------|---------------------|
| 12 | VU (barra) | Barra do verde ao vermelho com marcador de pico | Não |
| 13 | Espectro | 16 faixas de frequência espelhadas: graves no centro, agudos nas pontas | Não |
| 14 | Pulso (graves) | O brilho acompanha os graves | Sim |
| 15 | VU do centro | Barra que cresce do centro para as pontas, com marcador de pico | Não |
| 16 | VU por frequência | Como o VU do centro, mas a cor segue a frequência dominante | Não |
| 17 | Ondas na batida | A cada batida detectada nasce uma onda no centro | Não |
| 18 | Cor pelo som | A fita toda muda de cor: graves em vermelho, médios em verde, agudos em azul | Não |

### Música

- **Áudio do PC**: captura o som que o computador está tocando.
- **Microfone**: captura o som do ambiente (é a única opção no Android, que não permite capturar o áudio interno do aparelho).
- Controle de sensibilidade (que também ajusta a detecção de batidas) e ajuste automático de ganho.
- Como a página é servida por HTTP, o Chrome só libera a captura de áudio depois de uma configuração única (veja [Solução de problemas](#solução-de-problemas)).

### Rede Wi-Fi

- A placa mantém **sempre** a sua própria rede (modo Access Point) e, ao mesmo tempo, pode se conectar ao seu roteador.
- Pela página você procura redes, escolhe uma (ou digita o nome, inclusive de redes ocultas), informa a senha e conecta. A conexão é testada antes de ser salva. Se falhar, a página diz o motivo provável (senha incorreta, rede não encontrada ou tempo esgotado) e a placa volta à configuração anterior.
- A senha do Wi-Fi é enviada à placa cifrada, e o endereço IP recebido do roteador aparece no topo da página.
- No boot, a placa escolhe o canal menos disputado para a rede própria (ou usa o canal do seu roteador), com largura de canal de 20 MHz.
- A placa só tenta se conectar ao roteador quando **nenhum aparelho** está usando a rede própria. Assim ela não derruba quem está controlando a fita.
- A **potência do Wi-Fi** é ajustável pela página: a nova potência é testada por 25 segundos e volta sozinha ao valor anterior se você não confirmar. Se a placa reiniciar por queda de tensão, ela reduz a potência sozinha.

### Segurança e manutenção

- Login com usuário e senha, trocáveis pela página. Há bloqueio temporário após erros seguidos.
- Atualização do firmware pela rede (OTA), com senha.
- Modo de debug opcional, que liga telemetria na página e logs no Serial Monitor (desligado por padrão).

## Hardware necessário

| Item | Observação |
|------|------------|
| Placa com ESP32-C3 | Usado pelo autor: **LILYGO T8-C3 V1.0** e **ESP32-C3 Super Mini** (duas unidades) |
| Fita de LEDs endereçável WS2812B (ou compatível) | 5 V, ordem de cores GRB, protocolo de 800 kHz. Outros tipos podem funcionar editando `LED_TYPE` |
| Fonte de 5 V | Dimensione pela quantidade de LEDs (veja o aviso abaixo) |
| Cabo USB | Para a primeira gravação |
| Resistor de 300 a 500 Ω (recomendado) | Em série no fio de dados, perto da placa |
| Capacitor de 1000 µF, 6,3 V ou mais (recomendado) | Entre 5 V e GND, na entrada de energia da fita |
| Botão (opcional) | Só se não quiser usar o botão BOOT da placa |

> [!WARNING]
> Cada LED pode puxar até 60 mA no branco total. Uma fita de 144 LEDs pode chegar a cerca de 8,6 A, e uma de 300 LEDs, a cerca de 18 A. Use uma fonte compatível e, em fitas longas, injete energia em mais de um ponto. O autor mediu cerca de 1,15 A na alimentação com 32 LEDs em branco total e brilho máximo.

> [!NOTE]
> Resistor e capacitor são boas práticas gerais para fitas WS2812B e não foram testados como exigência deste projeto. Em muitas montagens o sinal de 3,3 V da placa funciona direto na fita. Se a sua fita for mais exigente, use um conversor de nível (por exemplo, um 74AHCT125).

Placas ESP32 de outras famílias (ESP32 clássico, S2, S3) **não foram testadas**: a lista de pinos, os pinos de inicialização e o botão padrão foram pensados para o ESP32-C3.

## Ligações (fiação)

| Fita de LEDs | Ligar em |
|--------------|----------|
| DIN (dados) | GPIO `1` na LILYGO T8-C3, ou GPIO `4` com o perfil Super Mini (pino padrão da primeira vez; depois você escolhe pela página) |
| 5 V | Fonte de 5 V (**não** pelo pino da placa em fitas grandes) |
| GND | GND da fonte **e** GND da placa (sempre em comum) |

```text
Fonte 5 V (+) ──────────────┬──────────────► 5 V da fita
                            │
              capacitor 1000 µF (recomendado)
                            │
Fonte 5 V (-) ──────────────┼──────────────► GND da fita
                            │
Placa ESP32-C3  GND ────────┘
Placa ESP32-C3  GPIO ──[ 330 Ω ]───────────► DIN da fita
Placa ESP32-C3  USB ── cabo USB (alimenta só a placa)
```

Observações:

- O pino `5V` dessas placas é o 5 V que vem da USB (as placas não têm conversor elevador). Confira o esquema da sua placa antes de alimentar uma fita por ele.
- Para o botão externo opcional, ligue um lado ao GPIO escolhido em `BUTTON_PIN` e o outro lado ao GND. Não use resistor, porque o código usa o resistor interno.
- Não segure o botão BOOT ao ligar ou reiniciar a placa: ela entraria no modo de gravação.

## Bibliotecas e configuração da IDE

### Programa e suporte à placa

1. Instale a [Arduino IDE](https://www.arduino.cc/en/software).
2. Instale o suporte ao ESP32 em **Ferramentas > Placa > Gerenciador de Placas**, procurando por `esp32` (pacote **esp32 by Espressif Systems**). Se precisar adicionar o endereço manualmente, ele está em **Arquivo > Preferências > URLs Adicionais**: `https://espressif.github.io/arduino-esp32/package_esp32_index.json`.
3. O projeto foi desenvolvido e usado com o **Arduino-ESP32 4.0.0**. O código inclui compatibilidade com os nomes de constantes de versões anteriores (3.x), mas elas não foram testadas em uma placa.

### Bibliotecas a instalar

Instale em **Ferramentas > Gerenciar Bibliotecas**:

| Biblioteca | Autor | Para que serve |
|------------|-------|----------------|
| `Adafruit NeoPixel` | Adafruit | Controle dos LEDs |
| `WebSockets` | Markus Sattler | Comunicação em tempo real com a página |

As demais bibliotecas usadas (`WiFi`, `WebServer`, `ESPmDNS`, `ArduinoOTA`, `Preferences` e as funções `esp_*`) já vêm com o suporte ao ESP32 e **não** precisam ser instaladas.

### Configuração da placa

| Ajuste | Valor |
|--------|-------|
| Placa | `ESP32C3 Dev Module` |
| USB CDC On Boot | `Enabled` (para ver o Serial Monitor pela USB) |
| Esquema de partição | O padrão da placa (a atualização OTA precisa de duas áreas de aplicativo) |

## Instalação e primeiro uso

1. Abra o arquivo `led_web_control/led_web_control.ino` na Arduino IDE. A pasta e o arquivo precisam manter o mesmo nome.
2. Se for usar a **ESP32-C3 Super Mini**, mude `BOARD_PROFILE_SUPERMINI` para `1` na seção de configurações.
3. Selecione a placa e a porta, e grave pelo cabo USB.
4. No celular ou no computador, conecte-se à rede Wi-Fi **`LED-Controller`** (senha `12345678`) e abra `http://192.168.4.1`.
5. Entre com o login de fábrica: usuário `admin` e senha `mudar123`.
6. **Troque a senha** no cartão **Conta**, em **Alterar usuário / senha**.
7. No cartão **Rede Wi-Fi**, procure e escolha a rede da sua casa (somente 2,4 GHz). Depois de conectar, o IP recebido aparece no topo da página.
8. No cartão **Fita de LEDs**, informe a quantidade de LEDs da sua fita. Se o fio de dados estiver em outro pino, escolha o pino correto.

Depois disso, a página também abre pelo IP mostrado no topo ou por `http://ledstrip.local` (o nome `ledstrip` também pode funcionar sem o `.local`, dependendo do seu roteador e do sistema).

> [!NOTE]
> Para a primeira conexão, prefira a rede própria da placa (`LED-Controller`). Se você estiver usando a rede da sua casa e trocar de rede pela página, a página perde o contato com a placa.

## O que você pode mudar pela interface web

Tudo abaixo é feito sem regravar a placa, e os valores ficam salvos na memória flash.

| Cartão | O que dá para mudar |
|--------|---------------------|
| Liga/desliga | Liga ou desliga a fita |
| Cor | Cor livre e 7 cores prontas (vermelho, verde, azul, ciano, magenta, amarelo, branco) |
| Brilho e velocidade | Brilho de 0 a 100% e velocidade dos efeitos de 1 a 100 |
| Efeito | Os 12 efeitos animados |
| Música (VU) | Fonte do som (Áudio do PC ou Microfone), os 7 efeitos musicais, sensibilidade e ajuste automático de ganho |
| Fita de LEDs | Quantidade de LEDs (de 1 até o menor valor entre `MAX_LEDS` e o que a memória livre comporta) e pino de dados da fita (a placa reinicia ao aplicar o pino) |
| Rede Wi-Fi | Procurar redes, conectar, esquecer a rede salva e ajustar a potência do Wi-Fi da placa |
| Conta | Alterar usuário e senha e sair da sessão |

A lista de pinos oferecida pela página **não inclui** o GPIO 9 (botão BOOT), os GPIO 11 a 19 (memória flash e USB) nem o pino do botão físico. Com `DEBUG_TELEMETRY` ligado e sem USB CDC ativo, os GPIO 20 e 21 também ficam de fora, porque o Serial os usa. O pino do LED comum da placa (`ONBOARD_LED_PIN`) aparece na lista com uma marcação, porque escolhê-lo faz o LED acender junto com os dados da fita.

## O que você pode mudar editando o código

As opções ficam na seção `CONFIGURAÇÕES`, no topo de `led_web_control.ino` (a única fora dela é `DEBUG_TELEMETRY`, um pouco acima). Altere o valor da linha `#define` (ou da constante) correspondente e grave de novo.

### Placa e desempenho

| Opção | Padrão | Descrição |
|-------|--------|-----------|
| `BOARD_PROFILE_SUPERMINI` | `0` | `1` ativa o perfil da ESP32-C3 Super Mini: pino de dados padrão GPIO4 e potência inicial do Wi-Fi de 13 dBm |
| `LED_PIN` | `1` | Pino de dados **padrão** da primeira vez (depois você escolhe pela página). Aceita 0 a 8, 10, 20 e 21 |
| `ONBOARD_LED_PIN` | `3` | GPIO do LED comum da placa (3 na LILYGO T8-C3, onde há um LED verde; 8 com o perfil Super Mini; `-1` desliga a marcação). A página marca esse pino na lista: se você ligar o fio de dados nele, o LED da placa acende junto com os dados da fita |
| `WIFI_TX_POWER` | não definido | Potência inicial do Wi-Fi (por exemplo `WIFI_POWER_13dBm`). Também ajustável pela página |
| `CPU_MHZ` | `160` | Frequência da CPU: 160, 120 ou 80. Menos MHz esquenta menos |
| `WIFI_LOW_LATENCY` | `1` | `1` mantém o Wi-Fi sempre ativo (comandos mais rápidos). `0` economiza energia, mas os comandos podem demorar de 100 a 500 ms |
| `DEBUG_TELEMETRY` | `0` | `1` liga telemetria na página (cartão Recursos da placa) e logs no Serial Monitor |

### Fita de LEDs, brilho e efeitos

| Opção | Padrão | Descrição |
|-------|--------|-----------|
| `MAX_LEDS` | `512` | Limite máximo do programa (de 1 a 2000). A quantidade realmente aceita também depende da memória livre. Cada LED usa cerca de 125 bytes de RAM (cerca de 25 do programa e cerca de 100 da biblioteca): com 512 LEDs são cerca de 64 KB. Veja a limitação de memória abaixo |
| `LED_HEAP_RESERVE` | `32768` | Memória livre, em bytes, que o programa sempre deixa de folga para o Wi-Fi e o servidor Web ao calcular quantos LEDs cabem. Aumente se a placa ficar instável com fitas longas |
| `DEFAULT_LEDS` | `32` | Quantidade inicial, antes de você escolher pela página |
| `LED_TYPE` | `NEO_GRB + NEO_KHZ800` | Ordem das cores e velocidade da fita. Se as cores saírem trocadas, tente `NEO_RGB` |
| `BRIGHTNESS_LIMIT` | `255` | Brilho real (0 a 255) que corresponde a 100% no slider |
| `BRIGHTNESS_GAMMA` | `2.2` | Curva do brilho. `1.0` deixa o slider linear |
| `BRIGHTNESS_MIN_LEVEL` | `2.0` | Nível mínimo do canal mais forte com o slider em 1% |
| `DITHER_BELOW` | `8224` | Abaixo deste brilho (cerca de 12% do máximo real) as cores fixas usam dithering |
| `RATE_MIN` | `6.0` | Velocidade com o slider em 1 (passos por segundo) |
| `RATE_MAX` | `150.0` | Velocidade com o slider em 100 (passos por segundo) |
| `RAINBOW_REVERSE` | `1` | Sentido do **movimento** do Arco-íris: `0` = as cores andam em direção ao início da fita (o lado da placa, onde entra o fio de dados); `1` = em direção ao fim (padrão). Não altera a ordem das cores. Aceita só 0 ou 1 |
| `RAINBOW_REVERSE_COLORS` | `1` | **Ordem** das cores do Arco-íris ao longo da fita, do início para o fim: `0` = vermelho, amarelo, verde, ciano, azul, magenta; `1` = vermelho, magenta, azul, ciano, verde, amarelo (padrão). Não altera o sentido do movimento. Aceita só 0 ou 1 |
| `FRAME_MS` | `10` | Intervalo entre quadros das animações, em milissegundos |
| `FIRE_COOLING` | `90` | Quanto o fogo esfria (maior deixa a chama mais baixa) |
| `FIRE_SPARKING` | `200` | Chance de nascer uma faísca nova no fogo (0 a 255) |
| `POLICE_CYCLE` | `50` | Duração do ciclo completo do Giroflex (vermelho e azul), em passos. Maior deixa mais lento. Com `50`, o ciclo dura cerca de 8 s com o slider em 1, 1,7 s em 50 e 0,33 s em 100. Precisa ser um inteiro a partir de 10 que divida 12800 sem resto (por exemplo 25, 40, 50, 64, 80 ou 100) |
| `POLICE_FLASHES` | `3` | Piscadas de cada lado do Giroflex, por ciclo (1 a 8) |

As duas opções do Arco-íris são independentes, então dá para combinar as quatro formas:

| Combinação | Movimento das cores | Ordem das cores, do início para o fim da fita |
|------------|---------------------|-----------------------------------------------|
| 0 e 0 | Para o início da fita | Vermelho, amarelo, verde, ciano, azul, magenta |
| 1 e 0 | Para o fim da fita | Vermelho, amarelo, verde, ciano, azul, magenta |
| 0 e 1 | Para o início da fita | Vermelho, magenta, azul, ciano, verde, amarelo |
| 1 e 1 (padrão) | Para o fim da fita | Vermelho, magenta, azul, ciano, verde, amarelo |

A primeira coluna mostra o valor de `RAINBOW_REVERSE` e depois o de `RAINBOW_REVERSE_COLORS`.

### Botão físico

| Opção | Padrão | Descrição |
|-------|--------|-----------|
| `BUTTON_ENABLED` | `1` | `0` remove o botão do programa |
| `BUTTON_PIN` | `9` | GPIO do botão. `9` é o botão BOOT da placa. Os GPIO 11 a 19 (memória flash e USB) são recusados na compilação |
| `BUTTON_ACTIVE_LOW` | `1` | `1` se o botão liga o pino ao GND (o normal), `0` se liga ao 3,3 V |
| `BUTTON_DEBOUNCE_MS` | `40` | Tempo de estabilização do sinal, que filtra o tremido do botão |

### Rede, login e atualização

| Opção | Padrão | Descrição |
|-------|--------|-----------|
| `AP_SSID` | `LED-Controller` | Nome da rede Wi-Fi própria da placa |
| `AP_PASS` | `12345678` | Senha da rede própria (mínimo de 8 caracteres). **Troque.** |
| `AP_CHANNEL` | `0` | `0` escolhe o canal menos disputado automaticamente. De `1` a `11` fixa o canal |
| `AP_FORCE_HT20` | `1` | `1` usa canal de 20 MHz (recomendado quando há muitos Wi-Fi por perto) |
| `LINK_RETRY_FIRST_MS` | `30000` | Espera antes da primeira tentativa de reconectar ao roteador (ms) |
| `LINK_RETRY_MAX_MS` | `300000` | Espera máxima entre tentativas (ms). A espera dobra a cada falha |
| `LINK_CONNECT_TIMEOUT_MS` | `15000` | Tempo máximo de cada tentativa (ms) |
| `STA_SSID` | vazio | Rede do roteador escrita no código (opcional). Só vale até você salvar uma rede pela página |
| `STA_PASS` | vazio | Senha da rede acima |
| `STATIC_IP_FOR_BUILTIN` | `1` | `1` usa IP fixo para a rede escrita no código. As redes escolhidas pela página sempre usam DHCP |
| `DEFAULT_USER` | `admin` | Usuário de fábrica |
| `DEFAULT_PASS` | `mudar123` | Senha de fábrica. **Troque pela página** |
| `RESET_AUTH_ON_BOOT` | `0` | `1` volta ao login de fábrica no próximo boot |
| `OTA_PASS` | `ledota1234` | Senha da atualização pela rede. **Troque.** |

Se você usar `STA_SSID`, o IP fixo vem das linhas `STATIC_IP_ADDR` (padrão `192.168.15.50`), `STATIC_GATEWAY`, `STATIC_SUBNET` e `STATIC_DNS`, que também podem ser editadas.

### Outras alterações possíveis no código

- **Cores prontas** da página: a lista `presets`, dentro do HTML do arquivo.
- **Novos efeitos**: exigem acrescentar o efeito no código (função de desenho e número) e na lista da página, que precisam ter a mesma numeração. Os efeitos de música ficam sempre depois dos demais, por isso um efeito animado novo empurra os números deles: ajuste `FIRST_AUDIO_MODE`, `MODE_BEAT_RIPPLES` e `NUM_MODES` e aumente `FX_NUMBERING` (o comentário ao lado explica por quê).
- **Nome da placa na rede**: `ledstrip`, usado no DHCP, no mDNS e na atualização OTA.

O código valida várias opções na compilação e mostra um erro claro quando o valor é inválido (por exemplo, `LED_PIN` entre 11 e 19, `AP_CHANNEL` fora de 0 a 11 ou `POLICE_CYCLE` que não divide 12800).

## Atualização pela rede (OTA)

Depois da primeira gravação por USB, é possível atualizar sem cabo:

1. Mantenha o computador na mesma rede da placa.
2. Na Arduino IDE, abra **Ferramentas > Porta** e escolha a porta de rede **`ledstrip`**.
3. Clique em **Carregar** e informe a senha (`OTA_PASS`).

Durante a atualização a fita mostra uma barra azul de progresso. Ao terminar fica verde, e vermelha indica erro.

Depois de atualizar, recarregue a página nos aparelhos que estavam com ela aberta: a página antiga continua na tela até ser recarregada, e a numeração dos efeitos pode ter mudado.

## Segurança

Este projeto foi pensado para uso **doméstico, em rede confiável**.

- A página e os comandos trafegam por **HTTP e WebSocket sem criptografia** (não há HTTPS). Quem estiver na mesma rede pode observar o tráfego.
- O login usa desafio e resposta (HMAC-SHA256), então a senha não trafega em texto puro. A senha do Wi-Fi é enviada cifrada com uma chave derivada do seu login, e, ao trocar a senha do login, a chave nova vai cifrada com a atual. Esses mecanismos são implementações próprias do projeto, **não foram auditados** e não substituem HTTPS.
- As sessões duram 7 dias sem uso, com no máximo 6 sessões ao mesmo tempo.
- Uma conexão de controle (WebSocket) que não se identifica em 5 segundos é encerrada, para não ocupar uma das vagas da placa.
- Após 5 erros seguidos de senha, o login é bloqueado por 15 segundos, depois 30, 60 e assim por diante, até 5 minutos.
- Troque as senhas de fábrica: a do login (`DEFAULT_PASS`, pela página), a da rede própria (`AP_PASS`) e a da atualização OTA (`OTA_PASS`).

## Limitações

- **Placas**: testado apenas em ESP32-C3 (LILYGO T8-C3 V1.0 e Super Mini). Outras famílias do ESP32 não foram testadas.
- **Núcleo do ESP32**: usado com o Arduino-ESP32 4.0.0. Outras versões não foram verificadas em placa.
- **Wi-Fi de 2,4 GHz apenas**: a placa não enxerga redes de 5 GHz.
- **Um só rádio**: a rede própria acompanha o canal do roteador quando a placa se conecta a ele. Por isso a placa só tenta conectar ao roteador quando nenhum aparelho está usando a rede própria, e demora um pouco mais para voltar ao roteador depois que o último aparelho sai.
- **Rede própria sempre ligada**: o rádio nunca "dorme", o que mantém a resposta rápida, mas faz a placa esquentar mais. As Super Mini são especialmente sensíveis a isso, e o ajuste de potência pela página existe por esse motivo.
- **Quantidade de LEDs**: o limite é `MAX_LEDS` (512 por padrão, até 2000 editando o código). Fitas longas atualizam menos vezes por segundo, porque o envio leva cerca de 30 µs por LED: com 512 LEDs são cerca de 43 quadros por segundo, contra 100 com fitas curtas. O comportamento do Wi-Fi com fitas muito longas não foi medido em placa.
- **Velocidade em fitas longas**: para não sobrecarregar a CPU, o Fogo, os Fogos de artifício e as Ondas na batida deixam de acelerar na parte alta do slider (com 512 LEDs, por volta de 70 a 80).
- **Demora para acender ao ligar**: a fita só acende depois que o Wi-Fi sobe. Pelo código, são cerca de 4 segundos procurando o melhor canal, mais até 10 segundos se houver um roteador para conectar.
- **Troca da quantidade de LEDs**: a fita é destruída e recriada com `new`, que é o jeito que o README da biblioteca Adafruit NeoPixel recomenda no lugar de `updateLength()`. Durante alguns milissegundos o pino de dados fica solto, o que pode causar um tremido breve na fita. Trocas muitas vezes seguidas não foram testadas em placa.
- **Memória em fitas longas**: no ESP32, a biblioteca Adafruit NeoPixel aloca, no primeiro envio, um bloco contínuo de cerca de 96 bytes por LED (estimativa a partir do código da biblioteca: cerca de 48 KB com 512 LEDs) e, se não conseguir, **não envia nada e não avisa**. Para evitar isso, o programa mede a memória livre e o maior bloco contínuo antes de criar a fita, deixa `LED_HEAP_RESERVE` bytes de folga e recusa o que não couber: a página oferece só o máximo possível naquele momento e mostra uma mensagem se um pedido for recusado. No boot, se a quantidade salva não couber, ela é reduzida e a página avisa. Essas contas são estimativas e não foram validadas em placa, e a folga padrão de 32 KB é um palpite razoável, não uma medida. Com `DEBUG_TELEMETRY` ligado, o cartão **Recursos da placa** mostra a memória livre e o maior bloco, para você conferir a folga.
- **Alternativa que não foi adotada**: existe uma forma de enviar os dados sem esse bloco grande, usada pelo componente `led_strip` da Espressif (periférico RMT com *encoder* em fluxo, ou SPI com DMA). Ela exige um driver próprio, não existe na biblioteca da Adafruit e depende da versão do Arduino-ESP32; com o RMT em fluxo, a Espressif alerta para falhas se as interrupções atrasarem, e o Wi-Fi fica sempre ativo neste projeto. Por isso não foi incluída sem testes em placa.
- **Uma única fita**, em um único pino de dados.
- **Interface somente em português.**
- **Áudio do PC**: depende do navegador (Chrome ou similar) e de uma configuração única por ser HTTP. No Android só o microfone está disponível.
- **Troca de pino**: a placa reinicia, e a fita precisa ter o fio movido para o novo pino.
- **Sem integrações externas**: não há MQTT, aplicativo, controle por voz ou agendamento (exceto a duração do efeito Nascer do sol).
- **Consumo elétrico**: a corrente cresce com a quantidade de LEDs e o brilho, e a fonte precisa suportar isso.

## Solução de problemas

| Problema | O que fazer |
|----------|-------------|
| As cores aparecem trocadas | Em `LED_TYPE`, troque `NEO_GRB` por `NEO_RGB` (ou outra ordem) |
| Um botão da página liga outro efeito depois de atualizar o firmware | A página aberta é a antiga: recarregue-a |
| A fita não acende | Confira o GND em comum, o pino escolhido no cartão **Fita de LEDs**, a quantidade de LEDs e se o fio está no pino de dados (DIN) |
| A fita só acende no pino antigo depois de trocar o pino | Passe o fio de dados para o pino novo. Se persistir, desligue a placa da USB e ligue de novo |
| Esqueci a senha | Coloque `RESET_AUTH_ON_BOOT` em `1`, grave, entre com `admin` e `mudar123`, troque a senha e volte o valor para `0` |
| A rede `LED-Controller` demora a aparecer ou a placa esquenta | Reduza a potência do Wi-Fi no cartão **Rede Wi-Fi**. Use uma fonte e um cabo USB bons e, se possível, um capacitor de 10 a 100 µF entre 5 V e GND perto da placa |
| A página fica lenta | A potência do Wi-Fi pode estar baixa demais: aumente-a no cartão **Rede Wi-Fi** |
| O celular diz que a rede própria está "sem internet" | É esperado, porque a rede da placa não dá acesso à internet. Mantenha a conexão e, se a página não abrir, desligue temporariamente os dados móveis |
| Muitas redes Wi-Fi por perto | Mantenha `AP_CHANNEL` em `0` (automático) e `AP_FORCE_HT20` em `1`, ou teste um canal fixo (1, 6 ou 11) |
| Áudio do PC não aparece no Chrome | Abra `chrome://flags/#unsafely-treat-insecure-origin-as-secure`, adicione o endereço da página (por exemplo `http://192.168.4.1`), ative a opção e reinicie o Chrome |
| Erro de compilação com `WIFI_BW_HT20` | O código já trata as versões 3.x e 4.x. Se a sua versão ainda reclamar, defina `LED_WIFI_BW_20MHZ` com o nome que o compilador sugerir |
| O LED verde da LILYGO T8-C3 fica aceso | Ele fica no GPIO3. Se o pino de dados escolhido no cartão **Fita de LEDs** for o 3, o LED acende junto com os dados da fita: escolha outro pino. Fora isso, ele não deve ficar aceso com este firmware, porque os pinos que a página oferece e que não estão em uso ficam flutuantes, sem pull-up |
| O Arco-íris flui para o lado oposto ao que eu quero | Em `RAINBOW_REVERSE`, troque o valor (o padrão é `1`; use `0` para o sentido oposto) e grave de novo. Isso só inverte o movimento das cores, sem mudar a ordem delas; se as cores estiverem trocadas (por exemplo, o vermelho aparece verde), o problema é `LED_TYPE` |
| A ordem das cores do Arco-íris está oposta à que eu quero (depois do vermelho vem o magenta, e eu queria o amarelo) | Troque `RAINBOW_REVERSE_COLORS` (o padrão é `1`; use `0` para a ordem oposta) e grave de novo. Isso não muda o sentido do movimento, que é escolhido por `RAINBOW_REVERSE` |
| A placa não inicia ao ligar | Verifique se o botão BOOT está solto e se a fita não está ligada em um pino de inicialização (GPIO 2, 8 ou 9) |

## Para desenvolvedores

O arquivo é um único sketch. Os módulos internos (login, potência do Wi-Fi, gerenciamento da rede, botão e efeitos) são separados por comentários no código.

### Rotas HTTP

São públicos só a página (`/`), o desafio de login (`/api/challenge`), o login (`/api/login`) e o logout (`/api/logout`, que apenas encerra a sessão do token enviado, se houver). Todas as outras rotas exigem o cabeçalho `X-Auth` com o token da sessão.

| Rota | Método | Função |
|------|--------|--------|
| `/` | GET | Página de controle (pública, para poder mostrar a tela de login). Usa `ETag`: se o navegador já tem a versão atual, a placa responde `304` sem reenviar a página |
| `/state` | GET | Estado atual da fita |
| `/api/challenge` | GET | Inicia o login (desafio) |
| `/api/login` | GET | Conclui o login e devolve o token |
| `/api/logout` | POST | Encerra a sessão |
| `/api/passwd` | POST | Altera usuário e senha (a chave nova vai cifrada com a atual) |
| `/api/leds` | POST | Troca a quantidade de LEDs (`n=<quantidade>`) e responde se foi aceita (`409` se não houver memória) |
| `/api/wifi/status` | GET | Estado da conexão Wi-Fi, canal e potência |
| `/api/wifi/scan` | GET, POST | Inicia a procura de redes (POST) e lê o resultado (GET) |
| `/api/wifi/connect` | POST | Conecta a uma rede |
| `/api/wifi/forget` | POST | Esquece a rede salva |
| `/api/wifi/power` | POST | Testa uma potência do Wi-Fi |
| `/api/wifi/power/keep` | POST | Confirma a potência em teste |
| `/api/info` | GET | Informações da placa (somente com `DEBUG_TELEMETRY` em `1`) |

### WebSocket (porta 81)

- A primeira mensagem precisa ser `auth=<token>`, em até 5 segundos. Qualquer outra coisa encerra a conexão.
- Depois, os comandos são texto no formato `chave=valor&chave=valor`. As chaves aceitas são `on`, `r`, `g`, `b`, `br`, `sp`, `mode` (número do efeito, de 0 a 18), `n` (quantidade de LEDs) e `pin` (pino de dados). Um pedido de quantidade que não cabe na memória é ignorado em silêncio por esse caminho; use `POST /api/leds` para receber a resposta.
- Mensagens binárias carregam o áudio analisado pela página: 1 byte com o nível geral, 16 bytes com as faixas de frequência e, opcionalmente, 1 byte com a força da batida detectada.

Exemplo de comando:

```text
r=255&g=80&b=0&br=70&mode=3
```

## Estrutura do repositório

```text
.
├── LICENSE
├── README.md
└── led_web_control/
    └── led_web_control.ino
```

O arquivo `LICENSE` contém o texto completo da GNU GPL v3.

## Autoria

Projeto criado por **Igor Isaias Banlian**, com a ajuda do **Claude Sonnet 5.5**, assistente de inteligência artificial da Anthropic, que colaborou na escrita do código e desta documentação.

## Licença

O código deste projeto é distribuído sob a **GNU General Public License, versão 3** (GPL v3, identificador SPDX `GPL-3.0-only`). O texto completo está no arquivo [LICENSE](LICENSE) e em [gnu.org/licenses/gpl-3.0.html](https://www.gnu.org/licenses/gpl-3.0.html).

Resumo informal, que não substitui o texto da licença e não é aconselhamento jurídico:

**O que a licença permite**

- Usar o programa para qualquer finalidade, inclusive comercial.
- Estudar o código e modificá-lo como quiser.
- Compartilhar cópias do código e de versões modificadas, de graça ou cobrando.
- Gravar o firmware em quantas placas você quiser.

**Sob quais condições** (valem quando você *distribui* o código ou o firmware compilado):

- Quem receber o firmware compilado também deve receber o **código-fonte correspondente** (ou uma oferta por escrito para obtê-lo), sob a mesma GPL v3. Por isso, versões modificadas também ficam sob a GPL v3 (é o chamado *copyleft*).
- Mantenha o aviso de copyright e a licença, e inclua o texto da licença na distribuição.
- Informe claramente quais modificações você fez.
- Não acrescente restrições além das previstas na GPL v3.
- Se você entregar um aparelho pronto (um produto de consumo) com este firmware, o usuário precisa conseguir instalar versões modificadas nele.
- O código é fornecido **sem garantia** de qualquer tipo, e o autor não responde por danos decorrentes do uso.

Se você apenas modifica e usa o programa em casa, sem distribuí-lo, não precisa publicar nada. Quem não cumprir as condições perde os direitos concedidos pela licença, com a possibilidade de regularizar a situação nos termos do texto da licença.

**Bibliotecas de terceiros**: elas têm licenças próprias, todas da família LGPL, que continuam valendo: Adafruit NeoPixel (LGPL 3), WebSockets (LGPL 2.1) e Arduino-ESP32 (LGPL 2.1). Ao distribuir um firmware compilado, respeite também os termos delas.

## Créditos

- [Adafruit NeoPixel](https://github.com/adafruit/Adafruit_NeoPixel), da Adafruit.
- [arduinoWebSockets](https://github.com/Links2004/arduinoWebSockets) (biblioteca `WebSockets`), de Markus Sattler.
- [Arduino-ESP32](https://github.com/espressif/arduino-esp32), da Espressif.
