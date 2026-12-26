/*
  LED Web Control
  Controle de fita de LEDs RGB endereçável (WS2812B / NeoPixel) por uma página Web hospedada
  na própria placa (ESP32-C3), sem aplicativo e sem servidor externo.

  Autoria: Igor Isaias Banlian, com a ajuda do Claude Sonnet 5.5 (Anthropic).
  Revisão: Claude Opus 5.6 (Anthropic).

  Copyright (C) 2026 Igor Isaias Banlian
  SPDX-License-Identifier: GPL-3.0-only

  This program is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, version 3 of the License.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <https://www.gnu.org/licenses/>.

  Placas usadas pelo autor: LILYGO T8-C3 V1.0 e ESP32-C3 Super Mini (para a Super Mini, ative
  BOARD_PROFILE_SUPERMINI mais abaixo). Outras placas e outras famílias do ESP32 não foram testadas.

  Bibliotecas necessárias (Gerenciador de Bibliotecas):
    - "Adafruit NeoPixel"  (Adafruit)
    - "WebSockets"         (Markus Sattler)

  Configuração da placa na Arduino IDE (versão do Arduino-ESP32 usada pelo autor: 4.0.0):
    Placa: "ESP32C3 Dev Module"
    USB CDC On Boot: "Enabled"   (para ver o Serial Monitor pela USB)

  Como usar:
    1) Grave o código (1ª vez pelo cabo USB).
    2) Conecte-se à rede Wi-Fi "LED-Controller" (senha 12345678) e abra http://192.168.4.1
    3) Login de fábrica: usuário "admin" / senha "mudar123" (troque na própria página,
       cartão "Conta"). Esqueceu a senha? Coloque RESET_AUTH_ON_BOOT em 1, grave,
       entre com o login de fábrica, troque a senha e volte para 0.
    4) Para usar a rede da sua casa, escolha-a no cartão "Rede Wi-Fi". O IP recebido do
       roteador aparece no topo da página, e também dá para abrir http://ledstrip.local
       (ou http://ledstrip, dependendo do roteador). STA_SSID / STA_PASS (abaixo) são
       opcionais: escrevem uma rede no código, que usa o IP fixo de STATIC_IP_*.

  PINO DE DADOS DA FITA: escolhido na página (cartão "Fita de LEDs"); ao aplicar, a placa reinicia.
  LED_PIN é só o padrão da 1ª vez.
  QUANTIDADE DE LEDS: escolhida na página (cartão "Fita de LEDs"), de 1 até MAX_LEDS, e fica salva.
  Todos os efeitos se adaptam ao comprimento escolhido. O máximo oferecido depende da memória livre da placa:
  o programa confere a memória antes de criar a fita e recusa o que não couber (veja LED_HEAP_RESERVE).

  BOTÃO FÍSICO: um aperto liga/desliga a fita. Por padrão usa o botão BOOT da placa (GPIO9); para
  usar um botão externo, troque BUTTON_PIN na seção CONFIGURAÇÕES. O botão RST não pode ser usado:
  ele só reinicia o chip. Não segure o BOOT ao ligar/reiniciar a placa (entraria no modo de gravação).

  PRODUÇÃO x DEBUG: DEBUG_TELEMETRY (logo abaixo deste texto) liga/desliga TODA a telemetria,
  os dados de debug na página e os logs do Serial. Padrão = 0 (produção).

  Atualização pela rede (OTA), depois da 1ª gravação:
    Arduino IDE > Ferramentas > Porta > porta de rede "ledstrip" e clique em Carregar.
    A senha pedida é OTA_PASS (abaixo). Durante a atualização a fita mostra uma barra azul
    de progresso; ao terminar fica verde (vermelha = erro).
*/

// ----- DEBUG / TELEMETRIA -----
//  0 = PRODUÇÃO (padrão): sem telemetria, sem informações de debug na página e sem logs no Serial.
//  1 = DEBUG: liga o cartão "Recursos da placa" (memória, temperatura, Wi-Fi, CPU), o "tempo ligada /
//      último reinício" no cartão Conta, o diagnóstico do ganho no áudio e os logs no Serial Monitor.
// Com 0, esse código nem é incluído no programa gravado nem na página enviada ao navegador.
#ifndef DEBUG_TELEMETRY
#define DEBUG_TELEMETRY 0
#endif
#if DEBUG_TELEMETRY
  #define DBG_PRINT(x)      Serial.print(x)
  #define DBG_PRINTLN(x)    Serial.println(x)
  #define DBG_PRINTF(...)   Serial.printf(__VA_ARGS__)
#else
  #define DBG_PRINT(x)      do { } while (0)
  #define DBG_PRINTLN(x)    do { } while (0)
  #define DBG_PRINTF(...)   do { } while (0)
#endif

#include <WiFi.h>
#include <esp_wifi.h>      // esp_wifi_set_bandwidth(): canal de 20 MHz
#if defined(__has_include)
  #if __has_include(<esp_arduino_version.h>)
    #include <esp_arduino_version.h>
  #endif
#endif
// Compatibilidade de núcleos: no Arduino-ESP32 4.x a constante de 20 MHz passou de WIFI_BW_HT20 para WIFI_BW20.
// Se a sua versão ainda reclamar do nome, defina manualmente aqui: #define LED_WIFI_BW_20MHZ <nome que o compilador sugerir>
#ifndef LED_WIFI_BW_20MHZ
  #if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 4)
    #define LED_WIFI_BW_20MHZ WIFI_BW20
  #else
    #define LED_WIFI_BW_20MHZ WIFI_BW_HT20
  #endif
#endif
#include <WebServer.h>
#include <WebSocketsServer.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <esp_random.h>
#include <esp_system.h>   // esp_reset_reason(): detecta reinício por queda de tensão (brownout)
#include <driver/gpio.h>    // gpio_reset_pin(): desconecta um pino de qualquer sinal de periférico
#include <new>               // std::nothrow: criar a fita sem derrubar o programa se faltar memória
#include <Preferences.h>
#include <Adafruit_NeoPixel.h>
#include <math.h>

// ====================== CONFIGURAÇÕES ======================
// ----- Perfil da placa -----
//  0 = LILYGO T8-C3 (padrão)
//  1 = ESP32-C3 Super Mini e clones: usa o GPIO4 (longe da antena cerâmica) e reduz a potência do
//      Wi-Fi, a correção mais citada para quedas de conexão (e possível aquecimento) nessas placas.
#ifndef BOARD_PROFILE_SUPERMINI
#define BOARD_PROFILE_SUPERMINI 0
#endif

#if BOARD_PROFILE_SUPERMINI
  #define LED_PIN          4
  #ifndef WIFI_TX_POWER
  #define WIFI_TX_POWER    WIFI_POWER_13dBm      // ponto de partida: 8,5 dBm deixava a página lenta e 19,5 dBm esquenta o regulador.
  #endif                                         // Ajuste pela página (cartão "Rede Wi-Fi" > Potência) até achar o melhor para a sua placa.
#else
  #define LED_PIN          1      // GPIO ligado ao DIN da fita
  // Placa esquentando ou Wi-Fi instável? Dá para ajustar a potência pela própria página (cartão "Rede Wi-Fi").
  // Para mudar o padrão no código, descomente: #define WIFI_TX_POWER WIFI_POWER_13dBm
#endif

// GPIO do LED comum da placa, ou -1 se não houver/for desconhecido. A página marca esse pino na lista, porque ligar o fio
// de dados nele faz o LED da placa acender junto com os dados. LILYGO T8-C3 V1.0: LED verde no GPIO3 (nível alto acende).
// ESP32-C3 Super Mini: LED azul no GPIO8 (nível baixo acende). Confira a sua placa e ajuste se for diferente.
#ifndef ONBOARD_LED_PIN
  #if BOARD_PROFILE_SUPERMINI
    #define ONBOARD_LED_PIN 8
  #else
    #define ONBOARD_LED_PIN 3
  #endif
#endif

// Frequência da CPU em MHz: 160 (padrão), 120 ou 80. Menos MHz = menos consumo e calor, mas cada
// quadro de animação demora mais (com DEBUG_TELEMETRY 1, veja "Recursos da placa" na página para medir).
#ifndef CPU_MHZ
#define CPU_MHZ 160
#endif

// 1 = Wi-Fi sempre ativo (comandos rápidos, esquenta mais).
// 0 = economia de energia do Wi-Fi (esquenta menos, mas os comandos podem demorar 100-500 ms).
#ifndef WIFI_LOW_LATENCY
#define WIFI_LOW_LATENCY 1
#endif

// ----- Botão físico que liga/desliga a fita -----
// BUTTON_ENABLED: 1 = botão ativo; 0 = sem botão (nada disso entra no programa).
// BUTTON_PIN: número do GPIO onde o botão está ligado. TROQUE SÓ ESTA LINHA para usar outro pino.
//   9  = botão BOOT que já vem na placa (padrão: não precisa de nenhum componente extra).
//   Botão externo: ligue um lado do botão ao GPIO escolhido e o outro lado ao GND (sem resistor: usa-se
//   o resistor interno). Pinos recomendados: 4, 5, 6, 7, 10 (e 0 ou 1 se não forem a fita ou a antena). O GPIO3 também
//   serve, menos na LILYGO T8-C3: lá ele tem o LED verde da placa, que o resistor interno do botão deixaria aceso fraco.
//   Evite: 2 e 8 (pinos de inicialização). Não dá para usar: 11 a 17 (memória flash do chip) e 18/19 (porta USB).
//   Os pinos 20 e 21 funcionam, desde que "USB CDC On Boot" esteja ativado na Arduino IDE.
// BUTTON_ACTIVE_LOW: 1 = o botão liga o pino ao GND ao ser apertado (o normal); 0 = liga ao 3,3 V.
// BUTTON_DEBOUNCE_MS: tempo em que o sinal precisa ficar estável para valer (filtra o "tremido" do botão).
#ifndef BUTTON_ENABLED
#define BUTTON_ENABLED 1
#endif
#ifndef BUTTON_PIN
#define BUTTON_PIN 9
#endif
#ifndef BUTTON_ACTIVE_LOW
#define BUTTON_ACTIVE_LOW 1
#endif
#ifndef BUTTON_DEBOUNCE_MS
#define BUTTON_DEBOUNCE_MS 40
#endif

#if BUTTON_ENABLED
  #if (BUTTON_PIN < 0) || (BUTTON_PIN > 21)
    #error "BUTTON_PIN invalido: o ESP32-C3 tem GPIO de 0 a 21."
  #endif
  #if (BUTTON_PIN >= 11) && (BUTTON_PIN <= 17)
    #error "BUTTON_PIN de 11 a 17 e da memoria flash do chip: escolha outro pino."
  #endif
  #if (BUTTON_PIN == 18) || (BUTTON_PIN == 19)
    #error "BUTTON_PIN 18 e 19 e a porta USB do chip: escolha outro pino."
  #endif
  #if BUTTON_PIN == LED_PIN
    #error "BUTTON_PIN nao pode ser o mesmo pino da fita de LEDs (LED_PIN): escolha outro."
  #endif
  #if (BUTTON_PIN == 2) || (BUTTON_PIN == 8)
    #warning "BUTTON_PIN 2 e 8 sao pinos de inicializacao: se o botao estiver apertado ao ligar, a placa pode nao iniciar."
  #endif
#endif
// Quantidade de LEDs: é escolhida NA PÁGINA (cartão "Fita de LEDs") e fica salva. Aqui ficam só os limites do programa.
#ifndef MAX_LEDS
#define MAX_LEDS         512   // MÁXIMO aceito (define o tamanho das variáveis). Cada LED usa ~125 bytes de RAM: ~25 do programa + ~100 da biblioteca NeoPixel no ESP32
#endif
#ifndef DEFAULT_LEDS
#define DEFAULT_LEDS     32    // valor da 1ª vez, antes de você escolher na página
#endif
#if (MAX_LEDS < 1) || (MAX_LEDS > 2000) || (DEFAULT_LEDS < 1) || (DEFAULT_LEDS > MAX_LEDS)
  #error "MAX_LEDS deve ficar entre 1 e 2000 e DEFAULT_LEDS entre 1 e MAX_LEDS."
#endif
// Memória: no ESP32 cada LED consome ~99 bytes: 3 do buffer de pixels + ~96 do bloco de transmissão que a biblioteca NeoPixel
// aloca no 1º envio (24 bits x 4 bytes por símbolo do periférico RMT). Se esse bloco não couber na memória, a biblioteca NÃO envia
// dados e a fita para sem nenhum aviso. Por isso, antes de criar a fita o programa confere a memória livre de verdade e só aceita
// uma quantidade que caiba, mantendo LED_HEAP_RESERVE bytes livres para o Wi-Fi e o servidor Web.
#ifndef LED_HEAP_RESERVE
#define LED_HEAP_RESERVE 32768
#endif
#define LED_PX_BYTES_PER_LED   3
#define LED_RMT_BYTES_PER_LED  96
#define LED_BYTES_PER_LED      (LED_PX_BYTES_PER_LED + LED_RMT_BYTES_PER_LED)
#define LED_OVERHEAD_BYTES     256
#define LED_TYPE         (NEO_GRB + NEO_KHZ800)  // Se as cores saírem trocadas, tente NEO_RGB

// Brilho real (0-255) que corresponde a 100% no slider.
// 255 = brilho máximo (o autor mediu ~1,15 A na alimentação com 32 LEDs em branco total). Reduza para limitar a corrente.
#define BRIGHTNESS_LIMIT 255

// Faixa da velocidade dos efeitos (passos por segundo), com escala exponencial
// no slider (parece linear ao olho). Slider 1 = RATE_MIN, slider 100 = RATE_MAX.
#define RATE_MIN         6.0f
#define RATE_MAX         150.0f

// Arco-íris (efeito 1): DUAS opções independentes, cada uma 0 ou 1. Dá para combinar as quatro formas.
// O PADRÃO É 1 NAS DUAS (opções ativadas).
//
// RAINBOW_REVERSE: sentido do MOVIMENTO das cores
//   0 = andam em direção ao INÍCIO da fita (o lado da placa, onde entra o fio de dados)
//   1 = andam em direção ao FIM da fita (padrão)
// RAINBOW_REVERSE_COLORS: ORDEM das cores ao longo da fita, olhando do início para o fim
//   0 = vermelho, amarelo, verde, ciano, azul, magenta
//   1 = vermelho, magenta, azul, ciano, verde, amarelo (padrão)
// Uma opção não altera a outra: a ordem das cores não muda o sentido do movimento, e vice-versa.
// Se o seu Arco-íris estiver fluindo para o lado oposto ao que você quer, troque RAINBOW_REVERSE (1 <-> 0).
#ifndef RAINBOW_REVERSE
#define RAINBOW_REVERSE         1
#endif
#ifndef RAINBOW_REVERSE_COLORS
#define RAINBOW_REVERSE_COLORS  1
#endif
#if (RAINBOW_REVERSE != 0) && (RAINBOW_REVERSE != 1)
  #error "RAINBOW_REVERSE deve ser 0 ou 1."
#endif
#if (RAINBOW_REVERSE_COLORS != 0) && (RAINBOW_REVERSE_COLORS != 1)
  #error "RAINBOW_REVERSE_COLORS deve ser 0 ou 1."
#endif

// Fogo (efeito 6)
#ifndef FIRE_COOLING
#define FIRE_COOLING     90    // quanto o fogo esfria (maior = chama mais baixa)
#endif
#ifndef FIRE_SPARKING
#define FIRE_SPARKING    200   // chance de nascer uma faísca nova (0-255)
#endif

// Giroflex da polícia (efeito 11)
// POLICE_CYCLE: passos de um ciclo completo (vermelho + azul), a partir de 10. Maior = mais lento. O slider de velocidade também
//   muda o ritmo: com 50, o ciclo dura ~8 s no slider 1, ~1,7 s no 50 e ~0,33 s no 100.
// POLICE_FLASHES: piscadas de cada lado, por ciclo (1 a 8).
#ifndef POLICE_CYCLE
#define POLICE_CYCLE     50
#endif
#ifndef POLICE_FLASHES
#define POLICE_FLASHES   3
#endif
static_assert(POLICE_CYCLE >= 10, "POLICE_CYCLE deve ser 10 ou mais.");
static_assert(POLICE_FLASHES >= 1 && POLICE_FLASHES <= 8, "POLICE_FLASHES deve ficar entre 1 e 8.");

// Taxa de atualização dos efeitos animados (ms por quadro).
// Em fitas longas o intervalo aumenta sozinho: o envio leva ~30 µs por LED (veja gFrameUs).
#define FRAME_MS         10

// Com a fita parada (cor fixa ou apagada) nada muda, então nada precisaria ser enviado. Mesmo assim o último quadro é reenviado
// neste intervalo (ms): a fita volta sozinha se a fonte dela for ligada depois da placa, e um ruído que troque a cor de algum
// LED dura no máximo isso. 0 = não reenviar.
#ifndef IDLE_REFRESH_MS
#define IDLE_REFRESH_MS  1000
#endif

// Curva de gama do slider de brilho. O olho não percebe luz de forma linear: sem isso, metade
// do curso do slider parece "tudo igual". Com 2.2 cada passo do slider parece o mesmo aumento.
// (Use 1.0 para um slider linear.)
#define BRIGHTNESS_GAMMA 2.2f

// Nível mínimo (0-255) do canal mais forte quando o slider está em 1%. Garante que a fita acende
// de verdade logo no começo do slider. Se 1% ainda parecer apagado, suba para 3 ou 4.
#define BRIGHTNESS_MIN_LEVEL 2.0f

// Abaixo deste brilho (≈12% do máximo real) as cores fixas usam "dithering": a placa alterna entre
// níveis vizinhos a cada quadro para a cor continuar exata mesmo com poucos níveis disponíveis.
#define DITHER_BELOW 8224

// ----- Login e atualização pela rede -----
#define DEFAULT_USER       "admin"      // login de FÁBRICA (a página permite trocar)
#define DEFAULT_PASS       "mudar123"
#define RESET_AUTH_ON_BOOT 0            // 1 = volta ao login de fábrica no próximo boot
const char* OTA_PASS = "ledota1234";    // senha da atualização pela rede (Arduino IDE): TROQUE

// Wi-Fi em modo Access Point (a própria placa cria a rede)
const char* AP_SSID = "LED-Controller";
const char* AP_PASS = "12345678";          // mínimo de 8 caracteres

// Canal do Wi-Fi próprio da placa.
//   0 = AUTOMÁTICO (recomendado): no boot a placa olha as redes ao redor e escolhe o canal menos disputado
//       (1, 6 ou 11). Se a sua rede de roteador estiver visível, usa o canal dela, porque o rádio do ESP32
//       acompanharia esse canal de qualquer jeito (ele só tem UM rádio).
//   1 a 11 = canal fixo. (Se a placa conectar a um roteador em outro canal, o Wi-Fi próprio muda junto.)
#ifndef AP_CHANNEL
#define AP_CHANNEL 0
#endif
// 1 = canal de 20 MHz (recomendado pela Espressif quando há muitos Wi-Fi por perto). O padrão costuma ser 40 MHz
//     (segundo a documentação da Espressif; não verificado para o ESP32-C3), que ocupa o dobro do espaço no ar e piora com a vizinhança.
#ifndef AP_FORCE_HT20
#define AP_FORCE_HT20 1
#endif
#if (AP_CHANNEL < 0) || (AP_CHANNEL > 11)
  #error "AP_CHANNEL: use 0 (automatico) ou um canal de 1 a 11."
#endif
// Tentativas de conectar ao roteador quando ele não está disponível (só acontecem SEM nenhum aparelho
// conectado ao Wi-Fi próprio): primeira espera, espera máxima (dobra a cada falha) e tempo máximo de cada tentativa.
#define LINK_RETRY_FIRST_MS      30000UL
#define LINK_RETRY_MAX_MS        300000UL
#define LINK_CONNECT_TIMEOUT_MS  15000UL

// Rede Wi-Fi escrita no código (OPCIONAL). Só vale enquanto nenhuma rede tiver sido salva pela
// página (cartão "Rede Wi-Fi"); depois que você salva uma pela página, ela passa a mandar.
// Deixe o SSID vazio para não usar nenhuma rede escrita no código.
const char* STA_SSID = "";
const char* STA_PASS = "";

// IP fixo, só para a rede escrita no código acima. As redes escolhidas pela página sempre usam DHCP
// (o IP que o roteador atribuir aparece na página).
#ifndef STATIC_IP_FOR_BUILTIN
#define STATIC_IP_FOR_BUILTIN  1                  // 1 = IP fixo; 0 = DHCP
#endif
#define STATIC_IP_ADDR         192, 168, 15, 50
#define STATIC_GATEWAY         192, 168, 15, 1
#define STATIC_SUBNET          255, 255, 255, 0
#define STATIC_DNS             192, 168, 15, 1
// ===========================================================

// LED_PIN é só o pino PADRÃO da 1ª vez: depois você escolhe o pino na página (cartão "Fita de LEDs") e ele fica salvo.
#if (LED_PIN < 0) || (LED_PIN > 21) || (LED_PIN == 11) || (LED_PIN >= 12 && LED_PIN <= 19)
  #error "LED_PIN invalido: no ESP32-C3 os GPIO 11 a 19 sao da memoria flash/USB. Use 0-8, 10, 20 ou 21."
#endif
#if (LED_PIN == 2) || (LED_PIN == 8) || (LED_PIN == 9)
  #warning "LED_PIN e um pino de inicializacao (GPIO 2, 8 ou 9): a fita ligada nele pode atrapalhar o boot. Prefira 3 a 7 ou 10."
#endif
// A fita é criada com "new" e o construtor normal (como a Adafruit recomenda), depois de ler a quantidade e o pino salvos.
// Para trocar a quantidade de LEDs ela é destruída e recriada: o programa NÃO usa updateLength().
Adafruit_NeoPixel* strip = nullptr;
int numLeds = DEFAULT_LEDS;                    // quantidade ATUAL de LEDs (escolhida na página)
int ledPin  = LED_PIN;                         // pino de dados ATUAL da fita (escolhido na página; vale após reiniciar)
bool     pinRestart   = false;                 // true = o pino foi trocado: a placa reinicia em instantes
uint32_t pinRestartAt = 0;

// Pinos que a página pode oferecer. Fora da lista: 9 (botão BOOT), 11 a 19 (o 11 não existe na placa, 12-17 = memória flash,
// 18-19 = USB), o pino do botão físico e, com DEBUG_TELEMETRY sem USB CDC, os pinos 20 e 21 (o Serial os usa).
// O pino do LED da placa (ONBOARD_LED_PIN) aparece na lista, mas a página o marca.
static bool ledPinAllowed(int p) {
  if (p == LED_PIN) return true;                 // o padrão escolhido no código sempre vale
  if (p < 0 || p > 21) return false;
  if (p == 9 || p == 11 || (p >= 12 && p <= 19)) return false;
#if BUTTON_ENABLED
  if (p == BUTTON_PIN) return false;
#endif
#if DEBUG_TELEMETRY && !(defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT)
  if (p == 20 || p == 21) return false;          // diagnóstico ligado e sem USB CDC: o Serial usa a UART0 nestes pinos
#endif
  return true;                                   // 0-8, 10, 20, 21
}

// IMPORTANTE: o ESP32 liga o sinal de saída do transmissor da fita ao pino por uma "matriz de pinos", e essa ligação
// SOBREVIVE ao reinício por software. Como o sinal é sempre o mesmo, cada pino já usado continuaria enviando os dados
// da fita (a fita passaria a funcionar em TODOS os pinos usados antes). Por isso, a cada boot (e antes de reiniciar)
// todos os outros pinos da lista são desconectados com gpio_reset_pin(). Nunca toca nos pinos 9, 11-19 nem no do botão.
// ATENÇÃO: gpio_reset_pin() deixa o pull-up interno LIGADO. Em pino com LED da placa (GPIO3 da LILYGO T8-C3: LED verde que
// acende em nível alto) esse pull-up passa uma corrente pequena pelo LED e o deixa aceso fraco o tempo todo. Por isso, logo
// depois, o pull-up é desligado (pino flutuante: não alimenta nada que esteja ligado nele).
static void ledPinsRelease() {
  for (int p = 0; p <= 21; p++) {
    if (p == ledPin || p == 9 || !ledPinAllowed(p)) continue;
#if DEBUG_TELEMETRY && !(defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT)
    if (p == 20 || p == 21) continue;            // sem USB CDC, o Serial do diagnóstico usa a UART0 nestes pinos
#endif
    gpio_reset_pin((gpio_num_t)p);
    gpio_set_pull_mode((gpio_num_t)p, GPIO_FLOATING);
  }
}
WebServer server(80);              // só entrega a página
WebSocketsServer webSocket(81);    // recebe os comandos em tempo real
Preferences prefs;

struct State {
  bool    on    = true;
  uint8_t r     = 255;
  uint8_t g     = 0;
  uint8_t b     = 120;
  uint8_t br    = 60;    // brilho em % (0-100)
  uint8_t mode  = 0;     // 0 sólida,1 arco-íris,2 respirar,3 perseguir,4 cintilar,5 varredura,
                         // (a numeração completa está em "Numeração dos efeitos", logo abaixo)
  uint8_t sp    = 50;    // velocidade 1-100
} st;

// Numeração dos efeitos (precisa bater com a lista da página):
//   0 Cor sólida, 1 Arco-íris, 2 Respirar, 3 Perseguir, 4 Cintilar, 5 Varredura,
//   6 Fogo, 7 Meteoro, 8 Scanner, 9 Fogos de artifício, 10 Nascer do sol, 11 Giroflex da polícia
//   --- a partir do 12 os efeitos reagem ao áudio (precisam da página capturando som) ---
//   12 VU (barra), 13 Espectro, 14 Pulso (graves), 15 VU do centro, 16 VU por frequência,
//   17 Ondas na batida, 18 Cor pelo som
#define FIRST_AUDIO_MODE   12
#define MODE_BEAT_RIPPLES  17
const uint8_t NUM_MODES = 19;
// Versão da numeração acima, gravada junto com o efeito. Aumente quando inserir um efeito no meio da lista e trate o caso em
// loadState(): sem isso, o número salvo por um firmware antigo passaria a apontar para outro efeito.
//   1 = sem o Giroflex (o 11 era o VU em barra); 2 = numeração atual.
#define FX_NUMBERING       2

// ----- Áudio (modos 12 a 18): dados enviados pela página via WebSocket -----
#define NUM_BANDS 16
uint8_t       audioT = 0;                 // nível geral recebido (0-255)
uint8_t       bandsT[NUM_BANDS];          // bandas de frequência recebidas (0-255)
unsigned long lastAudioMs = 0;
float         lvl = 0, peak = 0;          // nível suavizado e marcador de pico
float         bandSm[NUM_BANDS];          // bandas suavizadas
unsigned long peakHold = 0;

// 12800 é divisível por 100 (Respirar) e por 128 (Arco-íris). Nos efeitos que andam pela fita a fase é multiplicada por
// numLeds/32, e 12800·N/32 = 400·N é múltiplo de N e de 2N: a fase pode "dar a volta" sem saltos visíveis
// em qualquer quantidade de LEDs.
const float PHASE_WRAP = 12800.0f;

float         phase       = 0;
float         twAcc       = 0;
float         twAccS      = 0;   // acumulador de passos "espaciais" (escalados pelo comprimento da fita)
unsigned long lastFrameUs = 0;
unsigned long lastChange  = 0;
bool          forceRender = true;
bool          dirty       = false;
bool          wasOff      = false;
uint8_t       tw[MAX_LEDS];   // intensidades do efeito "cintilar"
bool          otaBusy     = false;   // true enquanto recebe uma atualização OTA
#if DEBUG_TELEMETRY
float         frameCostUs = 0;       // custo médio de desenhar+enviar um quadro (µs), para diagnóstico
#endif
int           otaLastLit  = -1;

// ===== AUTH_MODULE_BEGIN =====
namespace lc {
// ---------- SHA-256 / HMAC-SHA256 próprios (sem depender da versão do mbedtls) ----------
static const uint32_t SHA_K[64] = {
  0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
  0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
  0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
  0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
  0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
  0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
  0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
  0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};

struct Sha256 {
  uint32_t h[8];
  uint64_t total;
  uint8_t  buf[64];
  uint8_t  n;
};

#define SHA_ROR(x, c) (((x) >> (c)) | ((x) << (32 - (c))))

static void sha256Block(Sha256& s, const uint8_t* p) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++)
    w[i] = ((uint32_t)p[i*4] << 24) | ((uint32_t)p[i*4+1] << 16) | ((uint32_t)p[i*4+2] << 8) | p[i*4+3];
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = SHA_ROR(w[i-15], 7) ^ SHA_ROR(w[i-15], 18) ^ (w[i-15] >> 3);
    uint32_t s1 = SHA_ROR(w[i-2], 17) ^ SHA_ROR(w[i-2], 19) ^ (w[i-2] >> 10);
    w[i] = w[i-16] + s0 + w[i-7] + s1;
  }
  uint32_t a = s.h[0], b = s.h[1], c = s.h[2], d = s.h[3];
  uint32_t e = s.h[4], f = s.h[5], g = s.h[6], hh = s.h[7];
  for (int i = 0; i < 64; i++) {
    uint32_t S1 = SHA_ROR(e, 6) ^ SHA_ROR(e, 11) ^ SHA_ROR(e, 25);
    uint32_t ch = (e & f) ^ (~e & g);
    uint32_t t1 = hh + S1 + ch + SHA_K[i] + w[i];
    uint32_t S0 = SHA_ROR(a, 2) ^ SHA_ROR(a, 13) ^ SHA_ROR(a, 22);
    uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
    uint32_t t2 = S0 + mj;
    hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
  }
  s.h[0] += a; s.h[1] += b; s.h[2] += c; s.h[3] += d;
  s.h[4] += e; s.h[5] += f; s.h[6] += g; s.h[7] += hh;
}

static void sha256Init(Sha256& s) {
  static const uint32_t init[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                                   0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
  for (int i = 0; i < 8; i++) s.h[i] = init[i];
  s.total = 0;
  s.n = 0;
}

static void sha256Update(Sha256& s, const uint8_t* data, size_t len) {
  s.total += len;
  while (len > 0) {
    size_t take = 64 - s.n;
    if (take > len) take = len;
    memcpy(s.buf + s.n, data, take);
    s.n += take; data += take; len -= take;
    if (s.n == 64) { sha256Block(s, s.buf); s.n = 0; }
  }
}

static void sha256Final(Sha256& s, uint8_t out[32]) {
  uint64_t bits = s.total * 8;
  uint8_t pad = 0x80;
  sha256Update(s, &pad, 1);
  uint8_t zero = 0;
  while (s.n != 56) sha256Update(s, &zero, 1);
  uint8_t lenb[8];
  for (int i = 0; i < 8; i++) lenb[i] = (uint8_t)(bits >> (56 - 8 * i));
  sha256Update(s, lenb, 8);
  for (int i = 0; i < 8; i++) {
    out[i*4]   = (uint8_t)(s.h[i] >> 24);
    out[i*4+1] = (uint8_t)(s.h[i] >> 16);
    out[i*4+2] = (uint8_t)(s.h[i] >> 8);
    out[i*4+3] = (uint8_t)(s.h[i]);
  }
}

static void sha256(const uint8_t* data, size_t len, uint8_t out[32]) {
  Sha256 s; sha256Init(s); sha256Update(s, data, len); sha256Final(s, out);
}

// HMAC-SHA256 (chave de até 64 bytes)
static void hmacSha256(const uint8_t* key, size_t klen, const uint8_t* msg, size_t mlen, uint8_t out[32]) {
  uint8_t k[64] = {0};
  if (klen > 64) sha256(key, klen, k); else memcpy(k, key, klen);
  uint8_t ipad[64], opad[64];
  for (int i = 0; i < 64; i++) { ipad[i] = k[i] ^ 0x36; opad[i] = k[i] ^ 0x5c; }
  uint8_t inner[32];
  Sha256 s;
  sha256Init(s); sha256Update(s, ipad, 64); sha256Update(s, msg, mlen); sha256Final(s, inner);
  sha256Init(s); sha256Update(s, opad, 64); sha256Update(s, inner, 32); sha256Final(s, out);
}

static void toHex(const uint8_t* in, size_t n, char* out) {
  static const char* H = "0123456789abcdef";
  for (size_t i = 0; i < n; i++) { out[i*2] = H[in[i] >> 4]; out[i*2+1] = H[in[i] & 15]; }
  out[n*2] = 0;
}

static int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

static bool fromHex(const char* in, uint8_t* out, size_t n) {
  if (strlen(in) != n * 2) return false;
  for (size_t i = 0; i < n; i++) {
    int a = hexVal(in[i*2]), b = hexVal(in[i*2+1]);
    if (a < 0 || b < 0) return false;
    out[i] = (uint8_t)((a << 4) | b);
  }
  return true;
}

// Chave derivada: h = SHA256(salt ":" usuário ":" senha); depois (N-1) vezes h = SHA256(h || salt)
#define KDF_ROUNDS 2000
static void deriveKey(const char* saltHex, const char* user, const char* pass, uint8_t out[32]) {
  String msg = String(saltHex) + ":" + user + ":" + pass;
  uint8_t h[32];
  sha256((const uint8_t*)msg.c_str(), msg.length(), h);
  size_t sl = strlen(saltHex);
  uint8_t tmp[32 + 64];
  for (int i = 1; i < KDF_ROUNDS; i++) {
    memcpy(tmp, h, 32);
    memcpy(tmp + 32, saltHex, sl);
    sha256(tmp, 32 + sl, h);
  }
  memcpy(out, h, 32);
}

// Comparação em tempo constante
static bool constEq(const char* a, const char* b) {
  size_t la = strlen(a), lb = strlen(b);
  uint8_t diff = (la != lb) ? 1 : 0;
  for (size_t i = 0; i < lb; i++) diff |= (uint8_t)((i < la ? a[i] : 0) ^ b[i]);
  return diff == 0;
}
}  // namespace lc
using namespace lc;

// ---------------------------- Autenticação (login por desafio-resposta) ----------------------------
// Fluxo: a página pede um "nonce" (número aleatório de uso único) e a placa devolve também o "salt".
// A página calcula K = deriveKey(salt, usuário, senha) e responde HMAC-SHA256(K, nonce).
// A SENHA NUNCA TRAFEGA e a resposta não pode ser reaproveitada (o nonce vale uma vez só, 30 s).
// Se a resposta estiver certa, a placa cria um token de sessão aleatório (128 bits).
#define MAX_SESSIONS   6
#define SESSION_TTL_MS 604800000UL   // 7 dias sem uso
#define MAX_NONCES     4
#define NONCE_TTL_MS   30000UL

Preferences authPrefs;
String      authUser;
char        authSalt[33];      // 16 bytes em hex
char        authKeyHex[65];    // chave derivada (32 bytes em hex) — a senha em si não é guardada

struct Session { char tok[33]; uint32_t last; bool used; };
struct Nonce   { char n[33];   uint32_t t;    bool used; };
Session  sessions[MAX_SESSIONS];
Nonce    nonces[MAX_NONCES];

uint8_t  authFails  = 0;
uint32_t lockUntil  = 0;
bool     lockActive = false;

// WebSocket: cada conexão tem WS_AUTH_TIMEOUT_MS para mandar o token. Sem esse prazo, conexões abertas e nunca autenticadas
// ocupariam as poucas vagas do servidor (WEBSOCKETS_SERVER_CLIENT_MAX) e impediriam a página de conectar.
#define WS_AUTH_TIMEOUT_MS 5000UL
bool     wsAuthed[WEBSOCKETS_SERVER_CLIENT_MAX];
uint32_t wsConnAt[WEBSOCKETS_SERVER_CLIENT_MAX];     // quando conectou; 0 = já autenticada ou vaga livre

enum { AUTH_OK = 0, AUTH_BAD_NONCE = 1, AUTH_BAD_CREDS = 2, AUTH_LOCKED = 3, AUTH_BAD_PARAMS = 4 };

static void randHexStr(char* out, size_t nBytes) {
  uint8_t b[32];
  esp_fill_random(b, nBytes);
  toHex(b, nBytes, out);
}

void authSave() {
  authPrefs.begin("ledauth", false);
  authPrefs.putString("user", authUser);
  authPrefs.putString("salt", authSalt);
  authPrefs.putString("key", authKeyHex);
  authPrefs.end();
}

void authFactoryReset() {
  authUser = DEFAULT_USER;
  randHexStr(authSalt, 16);
  uint8_t k[32];
  deriveKey(authSalt, authUser.c_str(), DEFAULT_PASS, k);
  toHex(k, 32, authKeyHex);
  authSave();
}

void authLoad() {
  authPrefs.begin("ledauth", false);
#if RESET_AUTH_ON_BOOT
  authPrefs.clear();
#endif
  authUser = authPrefs.getString("user", "");
  String salt = authPrefs.getString("salt", "");
  String key  = authPrefs.getString("key", "");
  authPrefs.end();
  uint8_t tmp[32];
  if (authUser.length() == 0 || salt.length() != 32 || key.length() != 64 || !fromHex(key.c_str(), tmp, 32)) {
    authFactoryReset();
    DBG_PRINT("Login padrao criado -> usuario: ");
    DBG_PRINT(DEFAULT_USER);
    DBG_PRINT("  senha: ");
    DBG_PRINTLN(DEFAULT_PASS);
  } else {
    strcpy(authSalt, salt.c_str());
    strcpy(authKeyHex, key.c_str());
  }
}

// ----- Proteção contra tentativas em massa: 5 erros seguidos bloqueiam por 15 s, 30 s, 60 s... (máx. 5 min)
static bool isLocked(uint32_t& waitSecs) {
  if (!lockActive) return false;
  int32_t left = (int32_t)(lockUntil - millis());
  if (left <= 0) { lockActive = false; return false; }
  waitSecs = (uint32_t)((left + 999) / 1000);
  return true;
}

static void registerFail() {
  if (authFails < 250) authFails++;
  if (authFails >= 5) {
    int sh = authFails - 5;
    if (sh > 5) sh = 5;
    uint32_t secs = 15UL << sh;
    if (secs > 300) secs = 300;
    lockUntil  = millis() + secs * 1000UL;
    lockActive = true;
  }
}

// ----- Sessões
static bool sessionValid(const char* tok) {
  if (strlen(tok) != 32) return false;
  uint32_t now = millis();
  bool found = false;
  for (int i = 0; i < MAX_SESSIONS; i++) {
    if (!sessions[i].used) continue;
    if (now - sessions[i].last > SESSION_TTL_MS) { sessions[i].used = false; continue; }
    if (constEq(sessions[i].tok, tok)) { sessions[i].last = now; found = true; }
  }
  return found;
}

static void sessionCreate(char* out) {
  uint32_t now = millis();
  int slot = -1;
  for (int i = 0; i < MAX_SESSIONS; i++) if (!sessions[i].used) { slot = i; break; }
  if (slot < 0) {                       // tudo ocupado: substitui a sessão mais antiga
    uint32_t maxAge = 0;
    for (int i = 0; i < MAX_SESSIONS; i++) {
      uint32_t age = now - sessions[i].last;
      if (age >= maxAge) { maxAge = age; slot = i; }
    }
  }
  randHexStr(sessions[slot].tok, 16);
  sessions[slot].last = now;
  sessions[slot].used = true;
  strcpy(out, sessions[slot].tok);
}

static void sessionDestroy(const char* tok) {
  for (int i = 0; i < MAX_SESSIONS; i++)
    if (sessions[i].used && constEq(sessions[i].tok, tok)) sessions[i].used = false;
}

static void sessionsKeepOnly(const char* tok) {
  for (int i = 0; i < MAX_SESSIONS; i++)
    if (sessions[i].used && !constEq(sessions[i].tok, tok)) sessions[i].used = false;
}

// ----- Nonces (desafios de uso único)
static void nonceCreate(char* out) {
  uint32_t now = millis();
  int slot = -1;
  for (int i = 0; i < MAX_NONCES; i++)
    if (!nonces[i].used || now - nonces[i].t > NONCE_TTL_MS) { slot = i; break; }
  if (slot < 0) {                       // tudo ocupado: substitui o mais antigo
    uint32_t maxAge = 0;
    for (int i = 0; i < MAX_NONCES; i++) {
      uint32_t age = now - nonces[i].t;
      if (age >= maxAge) { maxAge = age; slot = i; }
    }
  }
  randHexStr(nonces[slot].n, 16);
  nonces[slot].t = now;
  nonces[slot].used = true;
  strcpy(out, nonces[slot].n);
}

static bool nonceConsume(const char* n) {
  if (strlen(n) != 32) return false;
  uint32_t now = millis();
  bool ok = false;
  for (int i = 0; i < MAX_NONCES; i++) {
    if (!nonces[i].used) continue;
    if (now - nonces[i].t > NONCE_TTL_MS) { nonces[i].used = false; continue; }
    if (constEq(nonces[i].n, n)) { nonces[i].used = false; ok = true; }
  }
  return ok;
}

// Confere HMAC-SHA256(chave do login, msg) contra a resposta em hexadecimal. No login, msg é o próprio nonce.
static bool checkProof(const char* msg, const char* respHex) {
  uint8_t key[32];
  if (!fromHex(authKeyHex, key, 32)) return false;
  uint8_t mac[32];
  hmacSha256(key, 32, (const uint8_t*)msg, strlen(msg), mac);
  char hex[65];
  toHex(mac, 32, hex);
  return constEq(hex, respHex);
}

// ----- Operações de alto nível (usadas pelos handlers HTTP)
int authChallenge(char* nonceOut, uint32_t& wait) {
  if (isLocked(wait)) return AUTH_LOCKED;
  nonceCreate(nonceOut);
  return AUTH_OK;
}

int authLogin(const char* u, const char* n, const char* r, char* tokOut, uint32_t& wait) {
  if (isLocked(wait)) return AUTH_LOCKED;
  if (!nonceConsume(n)) return AUTH_BAD_NONCE;          // expirado ou já usado (não conta como erro de senha)
  bool userOk  = constEq(u, authUser.c_str());
  bool proofOk = checkProof(n, r);
  if (userOk && proofOk) {
    authFails = 0;
    lockActive = false;
    sessionCreate(tokOut);
    return AUTH_OK;
  }
  registerFail();
  isLocked(wait);                                        // informa o tempo de espera, se acabou de bloquear
  return AUTH_BAD_CREDS;
}

static bool validUserName(const char* u) {
  size_t l = strlen(u);
  if (l < 1 || l > 24) return false;
  for (size_t i = 0; i < l; i++) {
    char c = u[i];
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '.' || c == '@' || c == '-';
    if (!ok) return false;
  }
  return true;
}

// Troca usuário/senha. Exige a prova da senha ATUAL, mesmo com a sessão já aberta. A chave nova vale tanto quanto a senha (quem a
// tiver consegue entrar), então ela vai CIFRADA com a chave atual, e a prova cobre todos os campos (ninguém os altera no caminho):
//   c = chaveNova XOR HMAC(K, "key-enc|" + nonce)
//   r = HMAC(K, "passwd|" + nonce + "|" + usuárioNovo + "|" + saltNovo + "|" + c)
int authChangePassword(const char* curTok, const char* n, const char* r,
                       const char* nu, const char* ns, const char* c, uint32_t& wait) {
  if (isLocked(wait)) return AUTH_LOCKED;
  if (!nonceConsume(n)) return AUTH_BAD_NONCE;
  uint8_t key[32];
  if (!fromHex(authKeyHex, key, 32)) return AUTH_BAD_PARAMS;
  String m = String("passwd|") + n + "|" + nu + "|" + ns + "|" + c;
  if (!checkProof(m.c_str(), r)) { registerFail(); isLocked(wait); return AUTH_BAD_CREDS; }
  uint8_t salt[16], enc[32], ks[32], nk[32];
  if (!validUserName(nu) || !fromHex(ns, salt, 16) || !fromHex(c, enc, 32)) return AUTH_BAD_PARAMS;
  m = String("key-enc|") + n;
  hmacSha256(key, 32, (const uint8_t*)m.c_str(), m.length(), ks);
  for (int i = 0; i < 32; i++) nk[i] = enc[i] ^ ks[i];
  authFails = 0;
  authUser = nu;
  strncpy(authSalt, ns, 32);   authSalt[32] = 0;
  toHex(nk, 32, authKeyHex);
  authSave();
  sessionsKeepOnly(curTok);    // encerra todas as outras sessões
  return AUTH_OK;
}

// ----- Pacote cifrado da configuração de Wi-Fi -----
// A página cifra "nome da rede + senha" com a chave do login (a mesma K) e o nonce de uso único. Assim a
// senha do Wi-Fi não trafega em claro, não pode ser alterada no caminho e não pode ser reaproveitada.
//   fluxo de chave = HMAC-SHA256(K, "wifi-enc|" + nonce + "|" + i)    cifrado = texto XOR fluxo
//   etiqueta       = HMAC-SHA256(K, "wifi-mac|" + nonce + "|" + cifrado em hex)
//   texto          = [tam. do nome][nome][tam. da senha][senha]       (bytes UTF-8, sem byte zero)
#define WIFI_PT_MAX 98     // 1 + 32 (nome) + 1 + 64 (senha)

int authWifiDecode(const char* n, const char* cHex, const char* tHex,
                   char* ssid, int& ssidLen, char* pass, int& passLen, uint32_t& wait) {
  if (isLocked(wait)) return AUTH_LOCKED;
  if (!nonceConsume(n)) return AUTH_BAD_NONCE;
  size_t hl = strlen(cHex);
  if (hl < 6 || (hl & 1) || hl > 2 * WIFI_PT_MAX) return AUTH_BAD_PARAMS;
  uint8_t key[32];
  if (!fromHex(authKeyHex, key, 32)) return AUTH_BAD_PARAMS;
  char msg[16 + 32 + 1 + 2 * WIFI_PT_MAX + 8];
  int ml = snprintf(msg, sizeof msg, "wifi-mac|%s|%s", n, cHex);
  uint8_t mac[32];
  hmacSha256(key, 32, (const uint8_t*)msg, ml, mac);
  char macHex[65];
  toHex(mac, 32, macHex);
  if (!constEq(macHex, tHex)) { registerFail(); isLocked(wait); return AUTH_BAD_CREDS; }   // quem não sabe a senha não passa
  uint8_t ct[WIFI_PT_MAX], pt[WIFI_PT_MAX];
  size_t cl = hl / 2;
  if (!fromHex(cHex, ct, cl)) return AUTH_BAD_PARAMS;
  for (size_t off = 0, blk = 0; off < cl; off += 32, blk++) {
    int kl = snprintf(msg, sizeof msg, "wifi-enc|%s|%u", n, (unsigned)blk);
    uint8_t ks[32];
    hmacSha256(key, 32, (const uint8_t*)msg, kl, ks);
    for (size_t j = 0; j < 32 && off + j < cl; j++) pt[off + j] = ct[off + j] ^ ks[j];
  }
  int sl = pt[0];
  if (sl < 1 || sl > 32 || (int)cl < 2 + sl) return AUTH_BAD_PARAMS;
  int pl = pt[1 + sl];
  if ((int)cl != 2 + sl + pl) return AUTH_BAD_PARAMS;
  if (pl != 0 && (pl < 8 || pl > 64)) return AUTH_BAD_PARAMS;       // 0 = rede aberta
  for (int i = 0; i < sl; i++) if (pt[1 + i] == 0) return AUTH_BAD_PARAMS;
  for (int i = 0; i < pl; i++) if (pt[2 + sl + i] == 0) return AUTH_BAD_PARAMS;
  memcpy(ssid, pt + 1, sl);        ssid[sl] = 0;  ssidLen = sl;
  memcpy(pass, pt + 2 + sl, pl);   pass[pl] = 0;  passLen = pl;
  authFails = 0;
  return AUTH_OK;
}
// ===== AUTH_MODULE_END =====

// ===== POWER_MODULE_BEGIN =====
// ---------------------------- Potência do Wi-Fi (ajustável pela página) ----------------------------
// Valores em quartos de dBm, como na biblioteca do ESP32: 34 = 8,5 dBm ... 78 = 19,5 dBm (máxima).
// Potência ALTA = sinal mais forte, mas picos de corrente de até ~500 mA: em placas com regulador fraco (Super Mini)
//   isso esquenta o regulador e pode derrubar a tensão (brownout), o que reinicia a placa.
// Potência BAIXA = menos calor e menos picos, mas o sinal fica fraco e a página fica lenta.
// Cada placa tem o seu ponto ideal, por isso a potência é ajustável pela página. Uma troca é só um TESTE de 25 s:
// se você não confirmar, a placa volta sozinha ao valor anterior (assim um valor ruim não te deixa sem acesso).
// Se a placa reiniciar por queda de tensão, ela desce sozinha um degrau de potência a cada reinício.
#define WP_TRIAL_MS 25000UL
static const int WP_STEPS[6] = {34, 44, 52, 60, 68, 78};         // 8,5 · 11 · 13 · 15 · 17 · 19,5 dBm
static Preferences powerPrefs;
static int      wpQ = 0;               // potência em uso (quartos de dBm); 0 = padrão do chip (máxima)
static int      wpPrev = 0;            // valor anterior, para voltar se o teste não for confirmado
static bool     wpTrial = false;
static uint32_t wpTrialEnd = 0;
static bool     wpAuto = false;        // true = a placa reduziu sozinha por causa de quedas de tensão

static bool wpValid(int q) {
  for (int i = 0; i < 6; i++) if (WP_STEPS[i] == q) return true;
  return false;
}
static void wpApply() { if (wpQ > 0) WiFi.setTxPower((wifi_power_t)wpQ); }
static void wpSave() {
  powerPrefs.begin("ledwifi", false);
  powerPrefs.putInt("txq", wpQ);
  powerPrefs.putBool("txauto", wpAuto);
  powerPrefs.end();
}
// Chamar no setup(), antes de ligar o Wi-Fi. brownout = o último reinício foi por queda de tensão.
static void wpLoad(bool brownout) {
  powerPrefs.begin("ledwifi", false);
  wpQ = powerPrefs.getInt("txq", 0);
  wpAuto = powerPrefs.getBool("txauto", false);
  powerPrefs.end();
  if (wpQ != 0 && !wpValid(wpQ)) wpQ = 0;                          // valor gravado inválido: ignora
#ifdef WIFI_TX_POWER
  if (wpQ == 0) wpQ = (int)WIFI_TX_POWER;                          // padrão escolhido no código (perfil da placa)
#endif
  if (brownout) {                                                  // caiu a tensão no boot anterior: desce um degrau
    int cur = wpQ > 0 ? wpQ : WP_STEPS[5];
    int idx = 0;
    for (int i = 0; i < 6; i++) if (WP_STEPS[i] < cur) idx = i;    // maior degrau abaixo do atual (mínimo: 8,5 dBm)
    wpQ = WP_STEPS[idx];
    wpAuto = true;
    wpSave();
  }
}
static bool wpTrialStart(int q) {
  if (!wpValid(q)) return false;
  if (!wpTrial) wpPrev = wpQ;                                      // um novo teste durante outro mantém o valor ORIGINAL
  wpQ = q;
  wpApply();
  wpTrial = true;
  wpTrialEnd = millis() + WP_TRIAL_MS;
  return true;
}
static bool wpConfirm() {
  if (!wpTrial) return false;
  wpTrial = false;
  wpAuto = false;
  wpSave();
  return true;
}
static void wpTick() {
  if (wpTrial && (int32_t)(millis() - wpTrialEnd) >= 0) {          // não confirmou a tempo: volta ao valor anterior
    wpTrial = false;
    wpQ = wpPrev;
    WiFi.setTxPower((wifi_power_t)(wpQ > 0 ? wpQ : WP_STEPS[5]));
  }
}
static int wpSecondsLeft() {
  if (!wpTrial) return 0;
  int32_t ms = (int32_t)(wpTrialEnd - millis());
  return ms <= 0 ? 0 : (int)((ms + 999) / 1000);
}
// ===== POWER_MODULE_END =====

// ===== WIFI_MODULE_BEGIN =====
// ---------------------------- Wi-Fi configurável pela página ----------------------------
// A conexão a uma rede nova é TESTADA antes de ser salva: se falhar (senha errada, rede fora do alcance),
// a placa volta sozinha para a rede anterior e nada é gravado. Tudo é feito sem travar o laço principal.
#define WF_TIMEOUT_MS    20000UL   // tempo máximo tentando conectar a uma rede nova
#define WF_MIN_FAIL_MS   3000UL    // o status oscila no começo: só aceita "falhou" depois disso
#define WF_SCAN_TIMEOUT  20000UL
#define WF_MAX_NETS      24

Preferences wifiPrefs;
String   wfSavedSsid, wfSavedPass;      // rede salva pela página (bytes crus; nunca contém byte zero)
bool     wfHasSaved = false;
enum { WF_IDLE = 0, WF_CONNECTING = 1, WF_OK = 2, WF_FAIL = 3 };
uint8_t  wfState = WF_IDLE;
uint8_t  wfFailCode = 0;                // 1 = rede não encontrada, 2 = não autenticou (senha?), 3 = tempo esgotado
String   wfPendSsid, wfPendPass;
uint32_t wfStartMs = 0;
volatile uint8_t wfLastReason = 0;      // motivo da última desconexão informado pelo Wi-Fi (0 = nenhum desde o início da tentativa)
uint8_t  wfScanState = 0;               // 0 = parada, 1 = procurando, 2 = pronta
uint32_t wfScanStartMs = 0;
String   wfScanJson;

// Nomes de rede são bytes quaisquer (acentos, espaços, símbolos): trafegam em hexadecimal para chegarem exatos.
static String bytesToHex(const String& s) {
  static const char* H = "0123456789abcdef";
  String o;
  o.reserve(s.length() * 2);
  for (size_t i = 0; i < s.length(); i++) { uint8_t b = (uint8_t)s[i]; o += H[b >> 4]; o += H[b & 15]; }
  return o;
}

static void wifiLoadSaved() {
  wifiPrefs.begin("ledwifi", false);
  wfSavedSsid = wifiPrefs.getString("ssid", "");
  wfSavedPass = wifiPrefs.getString("pass", "");
  wifiPrefs.end();
  wfHasSaved = wfSavedSsid.length() > 0;
}
static void wifiSaveNvs() {
  wifiPrefs.begin("ledwifi", false);
  wifiPrefs.putString("ssid", wfSavedSsid);
  wifiPrefs.putString("pass", wfSavedPass);
  wifiPrefs.end();
}
static void wifiClearNvs() {
  wifiPrefs.begin("ledwifi", false);
  wifiPrefs.remove("ssid");            // só a rede: a potência do Wi-Fi fica no mesmo espaço e não pode ser apagada junto
  wifiPrefs.remove("pass");
  wifiPrefs.end();
}
static bool wifiHasSta() { return wfHasSaved || strlen(STA_SSID) > 0; }

static void wifiDhcp() { WiFi.config(IPAddress(0, 0, 0, 0), IPAddress(0, 0, 0, 0), IPAddress(0, 0, 0, 0)); }
static void wifiBegin(const String& ssid, const String& pass) {
  WiFi.begin(ssid.c_str(), pass.length() ? pass.c_str() : nullptr);      // sem senha = rede aberta
}

// Conecta com o que estiver salvo: primeiro a rede da página (DHCP); se não houver, a rede do código.
static void wifiApplyStored() {
  if (wfHasSaved) {
    wifiDhcp();
    wifiBegin(wfSavedSsid, wfSavedPass);
  } else if (strlen(STA_SSID) > 0) {
#if STATIC_IP_FOR_BUILTIN
    if (!WiFi.config(IPAddress(STATIC_IP_ADDR), IPAddress(STATIC_GATEWAY), IPAddress(STATIC_SUBNET), IPAddress(STATIC_DNS)))
      DBG_PRINTLN("Falha ao configurar IP fixo.");
#else
    wifiDhcp();
#endif
    WiFi.begin(STA_SSID, STA_PASS);
  }
}

static bool wifiStartConnect(const String& ssid, const String& pass) {
  if (wfState == WF_CONNECTING) return false;
  wfPendSsid = ssid;
  wfPendPass = pass;
  wfState = WF_CONNECTING;
  wfFailCode = 0;
  wfStartMs = millis();
  WiFi.disconnect(false);              // false = mantém o Wi-Fi próprio da placa (modo AP) ligado
  wfLastReason = 0;
  wifiDhcp();
  wifiBegin(ssid, pass);
  return true;
}

static void wifiForget() {
  wfHasSaved = false;
  wfSavedSsid = "";
  wfSavedPass = "";
  wifiClearNvs();
  wfState = WF_IDLE;
  wfFailCode = 0;
  WiFi.disconnect(false);
  wifiApplyStored();                   // volta para a rede do código, se houver
}

static bool wifiScanStart() {
  if (wfState == WF_CONNECTING) return false;
  if (wfScanState == 1) return true;
  WiFi.scanDelete();
  WiFi.scanNetworks(true);             // assíncrona: não trava o programa
  wfScanState = 1;
  wfScanStartMs = millis();
  wfScanJson = "";
  return true;
}

static void wifiBuildScanJson(int n) {
  String hs[WF_MAX_NETS];
  int rs[WF_MAX_NETS], ch[WF_MAX_NETS], order[WF_MAX_NETS];
  bool sc[WF_MAX_NETS];
  int cnt = 0;
  for (int i = 0; i < n; i++) {
    String name = WiFi.SSID(i);
    if (name.length() == 0) continue;                       // rede oculta: use o campo manual
    String h = bytesToHex(name);
    int r = WiFi.RSSI(i);
    bool secure = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
    int dup = -1;
    for (int k = 0; k < cnt; k++) if (hs[k] == h) { dup = k; break; }
    if (dup >= 0) {                                         // várias antenas com o mesmo nome: fica a mais forte
      if (r > rs[dup]) { rs[dup] = r; sc[dup] = secure; ch[dup] = WiFi.channel(i); }
      continue;
    }
    int slot = cnt;
    if (cnt >= WF_MAX_NETS) {                               // lista cheia: só entra se for mais forte que a mais fraca
      int weakest = 0;
      for (int k = 1; k < cnt; k++) if (rs[k] < rs[weakest]) weakest = k;
      if (r <= rs[weakest]) continue;
      slot = weakest;
    } else {
      cnt++;
    }
    hs[slot] = h; rs[slot] = r; sc[slot] = secure; ch[slot] = WiFi.channel(i);
  }
  for (int k = 0; k < cnt; k++) order[k] = k;
  for (int a = 1; a < cnt; a++) {                           // mais forte primeiro
    int v = order[a], b = a - 1;
    while (b >= 0 && rs[order[b]] < rs[v]) { order[b + 1] = order[b]; b--; }
    order[b + 1] = v;
  }
  String j = "{\"state\":\"done\",\"nets\":[";
  for (int k = 0; k < cnt; k++) {
    int q = order[k];
    if (k) j += ",";
    j += "{\"h\":\"" + hs[q] + "\",\"r\":" + String(rs[q]) + ",\"s\":" + String(sc[q] ? 1 : 0) + ",\"c\":" + String(ch[q]) + "}";
  }
  j += "]}";
  wfScanJson = j;
}

// Com a senha errada, o roteador costuma só parar de responder no meio da autenticação, e o status do ESP32 não diz "senha errada".
// O motivo da desconexão diz: assim a página mostra a mensagem certa em vez de "tempo esgotado".
static bool wifiAuthReason(uint8_t r) {
  return r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || r == WIFI_REASON_HANDSHAKE_TIMEOUT ||
         r == WIFI_REASON_AUTH_FAIL || r == WIFI_REASON_AUTH_EXPIRE;
}

static void wifiFail(uint8_t code) {
  wfFailCode = code;
  wfState = WF_FAIL;
  WiFi.disconnect(false);
  wifiApplyStored();                   // volta sozinha para a rede que funcionava
}

// Chamar a cada volta do loop()
static void wifiTick() {
  uint32_t now = millis();
  if (wfScanState == 1) {
    int n = WiFi.scanComplete();
    if (n >= 0) {
      wifiBuildScanJson(n);
      WiFi.scanDelete();
      wfScanState = 2;
    } else if (n == WIFI_SCAN_FAILED || now - wfScanStartMs > WF_SCAN_TIMEOUT) {
      wfScanJson = "{\"state\":\"done\",\"nets\":[]}";
      WiFi.scanDelete();
      wfScanState = 2;
    }
  }
  if (wfState != WF_CONNECTING) return;
  wl_status_t st = WiFi.status();
  uint32_t el = now - wfStartMs;
  // Confere também o NOME: se a rede anterior demorar a soltar, o status ainda seria "conectado" (a ela), e a rede nova seria
  // gravada sem ter sido testada.
  if (st == WL_CONNECTED && WiFi.SSID() == wfPendSsid) {      // deu certo: só agora a rede é gravada
    wfSavedSsid = wfPendSsid;
    wfSavedPass = wfPendPass;
    wfHasSaved = true;
    wifiSaveNvs();
    wfState = WF_OK;
    wpApply();
  } else if (el > WF_TIMEOUT_MS) {
    wifiFail(wifiAuthReason(wfLastReason) ? 2 : 3);
  } else if (el > WF_MIN_FAIL_MS && st == WL_NO_SSID_AVAIL) {
    wifiFail(1);
  } else if (el > WF_MIN_FAIL_MS && st == WL_CONNECT_FAILED) {
    wifiFail(2);
  }
}

// Sinal (dBm) do aparelho MAIS FRACO conectado ao Wi-Fi próprio, medido pela placa; 0 = ninguém conectado.
static int wifiApClientRssi() {
  wifi_sta_list_t l;
  if (esp_wifi_ap_get_sta_list(&l) != ESP_OK || l.num < 1) return 0;
  int worst = 0;
  for (int i = 0; i < l.num; i++) { int r = l.sta[i].rssi; if (worst == 0 || r < worst) worst = r; }
  return worst;
}

static String wifiStatusJson() {
  bool sta = (WiFi.status() == WL_CONNECTED);
  String cur;
  if (sta)                          cur = WiFi.SSID();
  else if (wfState == WF_CONNECTING) cur = wfPendSsid;
  else if (wfHasSaved)              cur = wfSavedSsid;
  else                              cur = String(STA_SSID);
  const char* stn = (wfState == WF_CONNECTING) ? "connecting" : (wfState == WF_FAIL ? "fail" : (sta ? "ok" : "idle"));
  String ip = sta ? WiFi.localIP().toString() : String("");
  String j = "{";
  j += "\"state\":\"" + String(stn) + "\",";
  j += "\"fail\":" + String((int)wfFailCode) + ",";
  j += "\"sta\":" + String(sta ? 1 : 0) + ",";
  j += "\"h\":\"" + bytesToHex(cur) + "\",";
  j += "\"ip\":\"" + ip + "\",";
  j += "\"rssi\":" + String(sta ? (int)WiFi.RSSI() : 0) + ",";
  j += "\"saved\":" + String(wfHasSaved ? 1 : 0) + ",";
  j += "\"aph\":\"" + bytesToHex(String(AP_SSID)) + "\",";
  j += "\"apip\":\"" + WiFi.softAPIP().toString() + "\",";
  j += "\"apch\":" + String((int)WiFi.channel()) + ",";
  j += "\"apn\":" + String((int)WiFi.softAPgetStationNum()) + ",";
  j += "\"apr\":" + String(wifiApClientRssi()) + ",";
  j += "\"txq\":" + String(wpQ > 0 ? wpQ : WP_STEPS[5]) + ",";
  j += "\"txtrial\":" + String(wpSecondsLeft()) + ",";
  j += "\"txauto\":" + String(wpAuto ? 1 : 0) + "}";
  return j;
}
// ===== WIFI_MODULE_END =====

// ===== LINK_MODULE_BEGIN =====
// ---------------------------- Gerenciador do Wi-Fi próprio (AP) e da conexão com o roteador ----------------------------
// O PROBLEMA: o ESP32 tem UM rádio só. Toda vez que a parte "estação" procura ou tenta conectar a um roteador,
// o rádio sai do canal do Wi-Fi próprio da placa e o celular conectado a ela perde o sinal (a página some).
// Sem esses cuidados, num local onde a rede do roteador não existe o ESP32 ficaria tentando para sempre (e derrubando o
// celular). As regras são:
//   1) A reconexão automática do ESP32 fica DESLIGADA: só este código decide quando tentar.
//   2) Com algum aparelho conectado ao Wi-Fi próprio, a placa NÃO procura nem conecta a roteador nenhum.
//   3) Sem ninguém conectado, só tenta conectar se a rede estiver visível (varredura antes) ou se houver redes OCULTAS
//      por perto (a rede-alvo pode ser oculta), e espera cada vez mais entre as tentativas (30 s, 60 s, 2 min, 4 min, 5 min).
//   4) O canal do Wi-Fi próprio é escolhido no boot (ver AP_CHANNEL) e reavaliado quando ninguém está conectado.
#define LINK_MAX_SCAN 64
enum { LK_IDLE = 0, LK_SCANNING = 1, LK_CONNECTING = 2 };
static uint8_t  lkState = LK_IDLE;
static uint32_t lkNextMs = 0, lkStartMs = 0, lkBackoff = LINK_RETRY_FIRST_MS;
static int      linkApChannel = 0;

// Quanto "barulho" os outros Wi-Fi fazem no canal k: soma da potência (mW) de cada rede vista, multiplicada
// pela sobreposição de canais (canais a menos de 5 de distância se sobrepõem: 100%, 80%, 60%, 40%, 20%).
static float linkScore(int k, const int* chs, const int* rs, int n) {
  float sc = 0;
  for (int i = 0; i < n; i++) {
    int d = chs[i] > k ? chs[i] - k : k - chs[i];
    if (d >= 5) continue;
    sc += powf(10.0f, rs[i] / 10.0f) * (float)(5 - d) / 5.0f;
  }
  return sc;
}

// Entre os canais 1, 6 e 11 (os únicos que não se sobrepõem), o menos disputado. Empate: o primeiro (1).
static int linkPickChannel(const int* chs, const int* rs, int n, float& bestScore) {
  static const int CAND[3] = {1, 6, 11};
  int best = CAND[0];
  bestScore = linkScore(CAND[0], chs, rs, n);
  for (int c = 1; c < 3; c++) {
    float sc = linkScore(CAND[c], chs, rs, n);
    if (sc < bestScore) { bestScore = sc; best = CAND[c]; }
  }
  return best;
}

static bool linkTargetSsid(String& ssid) {            // a rede que a placa deve usar: a salva pela página ou a do código
  if (wfHasSaved) { ssid = wfSavedSsid; return true; }
  if (strlen(STA_SSID) > 0) { ssid = String(STA_SSID); return true; }
  return false;
}

// Lê o resultado de uma varredura: canal menos disputado, se a rede-alvo está visível e em que canal.
// hiddenCount = quantas redes OCULTAS (sem nome) apareceram. Uma rede-alvo oculta nunca aparece pelo nome, então,
// havendo redes ocultas por perto, vale tentar (só acontece sem ninguém conectado ao Wi-Fi próprio).
static void linkAnalyzeScan(int n, int& bestCh, float& bestScore, float& curScore, bool& targetSeen, int& targetCh, int& hiddenCount) {
  int chs[LINK_MAX_SCAN], rs[LINK_MAX_SCAN], cnt = 0;
  String target;
  bool hasTarget = linkTargetSsid(target);
  targetSeen = false; targetCh = 0; hiddenCount = 0;
  int targetRssi = -200;
  for (int i = 0; i < n; i++) {
    String nm = WiFi.SSID(i);
    int ch = WiFi.channel(i), r = WiFi.RSSI(i);
    if (nm.length() == 0) hiddenCount++;
    if (hasTarget && nm == target && r > targetRssi) { targetSeen = true; targetCh = ch; targetRssi = r; }
    if (nm == AP_SSID) continue;                          // o nosso próprio Wi-Fi não conta como interferência
    if (cnt < LINK_MAX_SCAN) { chs[cnt] = ch; rs[cnt] = r; cnt++; }
  }
  bestCh = linkPickChannel(chs, rs, cnt, bestScore);
  curScore = linkApChannel ? linkScore(linkApChannel, chs, rs, cnt) : bestScore;
}

static void linkStartAp(int ch) {
  WiFi.softAP(AP_SSID, AP_PASS, ch);
  linkApChannel = ch;
#if AP_FORCE_HT20
  esp_wifi_set_bandwidth(WIFI_IF_AP, LED_WIFI_BW_20MHZ);
  esp_wifi_set_bandwidth(WIFI_IF_STA, LED_WIFI_BW_20MHZ);
#endif
}

static void linkBackoff(uint32_t now) {
  lkNextMs = now + lkBackoff;
  lkBackoff = (lkBackoff * 2 > LINK_RETRY_MAX_MS) ? LINK_RETRY_MAX_MS : lkBackoff * 2;
  lkState = LK_IDLE;
}

// Chamar uma vez no setup(), depois de wifiLoadSaved(). A varredura inicial acontece ANTES de o Wi-Fi próprio
// existir, então não derruba ninguém.
static void wifiBootSequence() {
  WiFi.mode(WIFI_STA);
  int n = WiFi.scanNetworks(false, true, true, 300);      // bloqueante (alguns segundos), PASSIVA (só escuta: não transmite), inclui redes ocultas
  int bestCh = 1, targetCh = 0, hid = 0;
  float bs = 0, cs = 0;
  bool seen = false;
  linkApChannel = 0;
  if (n > 0) linkAnalyzeScan(n, bestCh, bs, cs, seen, targetCh, hid);
  bool possible = wifiHasSta() && (seen || hid > 0);       // a rede está visível, ou pode ser uma das ocultas
  WiFi.scanDelete();
  int ch = (AP_CHANNEL != 0) ? AP_CHANNEL : (seen ? targetCh : bestCh);
  if (ch < 1 || ch > 11) ch = bestCh;                     // o canal da rede pode ser 12 ou 13: usa o melhor entre 1, 6 e 11
  WiFi.mode(WIFI_AP_STA);
  wpApply();                                              // precisa vir depois do WiFi.mode()
  linkStartAp(ch);
  DBG_PRINT("Wi-Fi proprio no canal ");
  DBG_PRINTLN(ch);
  uint32_t now = millis();
  lkNextMs = now + LINK_RETRY_FIRST_MS;
  lkBackoff = LINK_RETRY_FIRST_MS;
  lkState = LK_IDLE;
  if (possible) {                                         // a rede do roteador está aqui: conecta agora (ninguém está no Wi-Fi próprio ainda)
    wifiApplyStored();
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < 10000) delay(250);
    if (WiFi.status() == WL_CONNECTED) { DBG_PRINT("Conectado! IP na sua rede: "); DBG_PRINTLN(WiFi.localIP()); }
    else { WiFi.disconnect(false); linkBackoff(millis()); }
  } else if (wifiHasSta()) {
    DBG_PRINTLN("Rede do roteador nao encontrada; so o Wi-Fi proprio por enquanto.");
  }
}

// Chamar a cada volta do loop()
static void linkTick() {
  uint32_t now = millis();
  if (wfState == WF_CONNECTING || wfScanState == 1) return;         // a página está mexendo no Wi-Fi: não atrapalhar
  if (WiFi.status() == WL_CONNECTED) {                              // conectado: nada a fazer, zera a espera
    lkState = LK_IDLE; lkBackoff = LINK_RETRY_FIRST_MS; lkNextMs = now + LINK_RETRY_FIRST_MS;
    return;
  }
  if (!wifiHasSta()) { lkState = LK_IDLE; return; }                // não há rede nenhuma para procurar
  int clients = WiFi.softAPgetStationNum();

  if (lkState == LK_SCANNING) {
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) {
      if (now - lkStartMs > 20000UL) { WiFi.scanDelete(); linkBackoff(now); }
      return;
    }
    int bestCh = 1, targetCh = 0, hid = 0;
    float bs = 0, cs = 0;
    bool seen = false;
    if (n > 0) linkAnalyzeScan(n, bestCh, bs, cs, seen, targetCh, hid);
    WiFi.scanDelete();
    if (clients > 0) { lkState = LK_IDLE; lkNextMs = now + LINK_RETRY_FIRST_MS; return; }   // alguém entrou durante a procura: não conecta
    if (seen || hid > 0) { wifiApplyStored(); lkState = LK_CONNECTING; lkStartMs = now; return; }   // visível (ou pode ser uma rede oculta); o Wi-Fi próprio acompanhará o canal do roteador
    // rede ausente: aproveita para reavaliar o canal (só se o canal atual estiver bem pior)
    if (n > 0 && AP_CHANNEL == 0 && linkApChannel && bestCh != linkApChannel && cs > bs * 2.0f + 1e-12f) linkStartAp(bestCh);
    linkBackoff(now);
    return;
  }
  if (lkState == LK_CONNECTING) {
    if (clients > 0) { WiFi.disconnect(false); linkBackoff(now); return; }   // alguém entrou: aborta para não derrubá-lo
    if (now - lkStartMs > LINK_CONNECT_TIMEOUT_MS) { WiFi.disconnect(false); linkBackoff(now); }
    return;
  }
  // LK_IDLE
  if (clients > 0) return;                                          // com alguém no Wi-Fi próprio, o rádio não é mexido
  if ((int32_t)(now - lkNextMs) < 0) return;
  WiFi.scanNetworks(true, true, true, 300);                         // assíncrona, PASSIVA (não transmite), com redes ocultas
  lkState = LK_SCANNING;
  lkStartMs = now;
}
// ===== LINK_MODULE_END =====

// ===== BUTTON_MODULE_BEGIN =====
// ---------------------------- Botão físico (liga/desliga) ----------------------------
// O sinal só é aceito depois de ficar estável por BUTTON_DEBOUNCE_MS (filtra o "tremido" mecânico do botão).
// Cada aperto gera UM evento, na hora em que o botão é apertado. Segurar o botão não repete.
#if BUTTON_ENABLED
static bool     btnRaw = false, btnStable = false;
static uint32_t btnChangedAt = 0;

static bool buttonReadPressed() {
  int v = digitalRead(BUTTON_PIN);
  return BUTTON_ACTIVE_LOW ? (v == LOW) : (v == HIGH);
}

static void buttonInit() {
  pinMode(BUTTON_PIN, BUTTON_ACTIVE_LOW ? INPUT_PULLUP : INPUT_PULLDOWN);
  btnRaw = btnStable = buttonReadPressed();   // se já estiver apertado ao ligar, só conta depois de soltar e apertar de novo
  btnChangedAt = millis();
}

// Devolve true uma única vez por aperto. Chamar a cada volta do loop().
static bool buttonPressedEvent() {
  bool r = buttonReadPressed();
  uint32_t now = millis();
  if (r != btnRaw) { btnRaw = r; btnChangedAt = now; }                 // mudou: recomeça a contar a estabilidade
  if (btnRaw != btnStable && now - btnChangedAt >= BUTTON_DEBOUNCE_MS) {
    btnStable = btnRaw;
    if (btnStable) return true;                                         // soltar não gera evento
  }
  return false;
}
#endif
// ===== BUTTON_MODULE_END =====


// ---------------------------- Página HTML ----------------------------
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="pt-BR">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Controle de LEDs</title>
<style>
  :root{--bg:#10121a;--card:#1a1e2b;--fg:#eef0f6;--mut:#8a90a6;--acc:#7c5cff;}
  *{box-sizing:border-box}
  body{margin:0;font-family:system-ui,Arial,sans-serif;background:var(--bg);color:var(--fg);
       display:flex;justify-content:center;padding:16px}
  .wrap{width:100%;max-width:460px}
  h1{font-size:1.3rem;margin:4px 0 4px;text-align:center}
  #conn{text-align:center;font-size:.8rem;color:var(--mut);margin-bottom:14px}
  .card{background:var(--card);border-radius:16px;padding:16px;margin-bottom:14px}
  .row{display:flex;justify-content:space-between;align-items:center;margin-bottom:8px;color:var(--mut);font-size:.9rem}
  .row b{color:var(--fg)}
  button{font:inherit;border:0;border-radius:12px;cursor:pointer;color:var(--fg);background:#2a2f42;padding:12px}
  #pwr{width:100%;font-size:1.1rem;font-weight:600;background:#3a2230}
  #pwr.on{background:#1f4d3a}
  #pwr::before{content:"";display:inline-block;width:12px;height:12px;border-radius:50%;
               background:#ff5b6e;margin-right:10px;vertical-align:middle}
  #pwr.on::before{background:#3dff9a;box-shadow:0 0 8px #3dff9a}
  input[type=color]{width:100%;height:60px;border:0;border-radius:12px;background:none;padding:0}
  input[type=range]{width:100%;accent-color:var(--acc)}
  .grid{display:grid;grid-template-columns:1fr 1fr;gap:8px}
  .m.sel{background:var(--acc)}
  .sw{display:flex;gap:8px;margin-top:10px}
  .sw span{flex:1;height:34px;border-radius:10px;cursor:pointer;border:2px solid #0004}
  .vu{height:10px;border-radius:6px;background:#0005;margin:12px 0;overflow:hidden}
  .vu i{display:block;height:100%;width:0;background:linear-gradient(90deg,#3dff9a,#ffe000,#ff3b3b)}
  .note{font-size:.8rem;color:var(--mut);margin-top:10px;line-height:1.35}
  .chk{display:flex;gap:8px;align-items:center;margin-top:12px;font-size:.9rem;color:var(--mut)}
  button:disabled{opacity:.4;cursor:default}
  body.loading .wrap{opacity:.45;pointer-events:none}
  #login{display:none;width:100%;max-width:380px;margin:10vh auto 0}
  body.anon #login{display:block}
  body.anon .wrap{display:none}
  .lcard{background:var(--card);border-radius:16px;padding:24px}
  input[type=text],input[type=password],input[type=number]{width:100%;background:#0004;border:1px solid #ffffff22;border-radius:10px;
       padding:12px;color:var(--fg);font:inherit;margin-top:10px;outline:none}
  input[type=text]:focus,input[type=password]:focus,input[type=number]:focus{border-color:var(--acc)}
  .primary{background:var(--acc);font-weight:600}
  .err{color:#ff6b7a;font-size:.85rem;text-align:center;margin-top:12px;min-height:18px}
  summary.sum{cursor:pointer;color:var(--mut);font-size:.9rem}
  #netinfo{text-align:center;font-size:.8rem;color:var(--mut);margin:-8px 0 14px}
  #wfStat{white-space:pre-line}
  select{width:100%;background:#0004;color:var(--fg);border:1px solid #ffffff22;border-radius:10px;padding:12px;font:inherit;margin-top:8px}
  select option{background:#1a1e2b;color:#eef0f6}
  .wn{display:flex;justify-content:space-between;gap:10px;width:100%;margin-top:6px;text-align:left}
  .wn .nm{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
  .wn .inf{color:var(--mut);font-size:.8rem;white-space:nowrap}
  .wn.sel{background:var(--acc)}
  .wn.sel .inf{color:var(--fg)}
)rawliteral"
#if DEBUG_TELEMETRY
R"rawliteral(  #info{white-space:pre-line}
)rawliteral"
#endif
R"rawliteral(</style>
</head>
<body class="anon">
<div id="login">
  <div class="lcard">
    <h1>Controle da Fita de LEDs</h1>
    <div class="note" style="text-align:center;margin:4px 0 14px">Entre para continuar</div>
    <input id="lu" type="text" autocomplete="username" placeholder="Usuário" autocapitalize="none" spellcheck="false">
    <input id="lp" type="password" autocomplete="current-password" placeholder="Senha">
    <label class="chk"><input type="checkbox" id="lrem" checked> Manter conectado neste aparelho</label>
    <button id="lbtn" class="primary" style="width:100%;margin-top:14px">Entrar</button>
    <div class="err" id="lerr"></div>
  </div>
</div>
<div class="wrap">
  <h1>Controle da Fita de LEDs</h1>
  <div id="conn">Conectando...</div>
  <div id="netinfo"></div>

  <div class="card"><button id="pwr">...</button></div>

  <div class="card">
    <div class="row"><span>Cor</span></div>
    <input type="color" id="color" value="#ff0078" autocomplete="off">
    <div class="sw" id="sw"></div>
  </div>

  <div class="card">
    <div class="row"><span>Brilho</span><b id="brv">0%</b></div>
    <input type="range" id="br" min="0" max="100" autocomplete="off">
    <div class="row" style="margin-top:14px"><span>Velocidade (efeitos)</span><b id="spv">0</b></div>
    <input type="range" id="sp" min="1" max="100" autocomplete="off">
  </div>

  <div class="card">
    <div class="row"><span>Efeito</span></div>
    <div class="grid" id="modes"></div>
  </div>

  <div class="card">
    <div class="row"><span>Música (VU)</span><b id="astat">Parado</b></div>
    <div class="grid">
      <button id="bScr">Áudio do PC</button>
      <button id="bMic">Microfone</button>
    </div>
    <button id="bStop" style="width:100%;margin-top:8px">Parar</button>
    <div class="vu"><i id="vu"></i></div>
    <div class="row"><span>Efeito musical</span></div>
    <div class="grid" id="modesA"></div>
    <div class="row" style="margin-top:14px"><span>Sensibilidade (e das batidas)</span><b id="sev">50</b></div>
    <input type="range" id="se" min="0" max="100" value="50" autocomplete="off">
    <label class="chk"><input type="checkbox" id="auto" checked autocomplete="off"> Ajuste automático de ganho</label>
    <div class="note" id="amsg"></div>
  </div>

  <div class="card">
    <div class="row"><span>Fita de LEDs</span><b id="nledInfo"></b></div>
    <input id="nled" type="number" inputmode="numeric" min="1" max="512" step="1" autocomplete="off" placeholder="Quantidade de LEDs">
    <button id="bN" style="width:100%;margin-top:8px">Aplicar quantidade</button>
    <div class="note" id="nMsg"></div>
    <div class="note">Ao trocar, a fita é apagada e todos os efeitos se adaptam ao novo comprimento. O máximo oferecido depende da memória livre da placa. Cada LED pode puxar até 60 mA no branco total: confira se a sua fonte aguenta a quantidade escolhida.</div>
    <div class="row" style="margin-top:18px"><span>Pino de dados da fita</span><b id="pinInfo"></b></div>
    <select id="pinSel" autocomplete="off"></select>
    <button id="bPin" style="width:100%;margin-top:8px">Aplicar pino e reiniciar a placa</button>
    <div class="note" id="pinMsg"></div>
    <div class="note">É o pino da placa onde está ligado o fio de dados (DIN) da fita. Ao aplicar, a placa reinicia sozinha e a página reconecta em alguns segundos: depois, passe o fio para o pino escolhido. Os pinos 9 (botão BOOT), 11 a 19 (memória e USB) e o do botão físico não aparecem na lista.</div>
  </div>

  <div class="card">
    <div class="row"><span>Rede Wi-Fi</span></div>
    <div class="note" id="wfStat" style="margin-top:0"></div>
    <button id="bScan" style="width:100%;margin-top:12px">Procurar redes</button>
    <div id="wfList"></div>
    <input id="wfSsid" type="text" placeholder="Nome da rede (escolha acima ou digite)" autocapitalize="none" autocomplete="off" spellcheck="false">
    <input id="wfPass" type="password" placeholder="Senha da rede" autocomplete="new-password">
    <label class="chk"><input type="checkbox" id="wfShow" autocomplete="off"> Mostrar senha</label>
    <button id="bWf" class="primary" style="width:100%;margin-top:12px">Conectar</button>
    <button id="bWfForget" style="width:100%;margin-top:8px">Esquecer a rede salva</button>
    <div class="note" id="wfMsg"></div>
    <div class="row" style="margin-top:18px"><span>Potência do Wi-Fi da placa</span></div>
    <select id="wfPow" autocomplete="off"></select>
    <button id="bPow" style="width:100%;margin-top:8px">Testar esta potência</button>
    <button id="bPowKeep" class="primary" style="width:100%;margin-top:8px;display:none">Manter esta potência</button>
    <div class="note" id="powMsg"></div>
    <div class="note">Potência alta = sinal mais forte, mas a placa esquenta e pode reiniciar por queda de tensão. Potência baixa = esquenta menos, mas a página fica lenta. A nova potência é só um teste de 25 segundos: se você não tocar em "Manter", ela volta sozinha ao valor anterior.</div>
    <div class="note">A placa só enxerga redes de 2,4 GHz. Para configurar com segurança, conecte-se ao Wi-Fi próprio da placa: se você estiver usando a rede da sua casa e trocar de rede, esta página perde o contato e o novo IP só aparece depois que você voltar a acessar.</div>
  </div>

  <div class="card">
    <div class="row"><span>Conta</span><b id="whoami"></b></div>
    <button id="bOut" style="width:100%">Sair</button>
)rawliteral"
#if DEBUG_TELEMETRY
R"rawliteral(    <div class="note" id="diag"></div>
)rawliteral"
#endif
R"rawliteral(    <details style="margin-top:14px">
      <summary class="sum">Alterar usuário / senha</summary>
      <input id="cp0" type="password" placeholder="Senha atual" autocomplete="current-password">
      <input id="cu" type="text" placeholder="Novo usuário (deixe vazio para manter)" autocapitalize="none" spellcheck="false">
      <input id="cp1" type="password" placeholder="Nova senha (mínimo 6 caracteres)" autocomplete="new-password">
      <input id="cp2" type="password" placeholder="Repita a nova senha" autocomplete="new-password">
      <button id="bPw" style="width:100%;margin-top:12px">Salvar nova senha</button>
      <div class="note" id="pwmsg"></div>
    </details>
)rawliteral"
#if DEBUG_TELEMETRY
R"rawliteral(    <details style="margin-top:12px">
      <summary class="sum">Recursos da placa</summary>
      <button id="bInfo" style="width:100%;margin-top:10px">Atualizar</button>
      <div class="note" id="info"></div>
    </details>
)rawliteral"
#endif
R"rawliteral(  </div>
</div>

<script>
const $ = id => document.getElementById(id);

// ---------- SHA-256 / HMAC-SHA256 em JS puro (crypto.subtle não existe em páginas HTTP) ----------
const SHA_K = new Uint32Array([
  0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
  0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
  0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
  0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
  0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
  0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
  0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
  0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
]);
function ror(x, c){ return (x >>> c) | (x << (32 - c)); }
function sha256(data){
  const l = data.length;
  const nb = (l + 9 + 63) >> 6;
  const buf = new Uint8Array(nb * 64);
  buf.set(data);
  buf[l] = 0x80;
  const dv = new DataView(buf.buffer);
  dv.setUint32(buf.length - 8, Math.floor(l / 0x20000000));
  dv.setUint32(buf.length - 4, (l << 3) >>> 0);
  const h = new Uint32Array([0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19]);
  const w = new Uint32Array(64);
  for(let off = 0; off < buf.length; off += 64){
    for(let t = 0; t < 16; t++) w[t] = dv.getUint32(off + t * 4);
    for(let t = 16; t < 64; t++){
      const s0 = ror(w[t-15], 7) ^ ror(w[t-15], 18) ^ (w[t-15] >>> 3);
      const s1 = ror(w[t-2], 17) ^ ror(w[t-2], 19) ^ (w[t-2] >>> 10);
      w[t] = w[t-16] + s0 + w[t-7] + s1;
    }
    let a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for(let t = 0; t < 64; t++){
      const S1 = ror(e, 6) ^ ror(e, 11) ^ ror(e, 25);
      const ch = (e & f) ^ (~e & g);
      const t1 = (hh + S1 + ch + SHA_K[t] + w[t]) >>> 0;
      const S0 = ror(a, 2) ^ ror(a, 13) ^ ror(a, 22);
      const mj = (a & b) ^ (a & c) ^ (b & c);
      const t2 = (S0 + mj) >>> 0;
      hh = g; g = f; f = e; e = (d + t1) >>> 0; d = c; c = b; b = a; a = (t1 + t2) >>> 0;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
  }
  const out = new Uint8Array(32);
  const ov = new DataView(out.buffer);
  for(let i = 0; i < 8; i++) ov.setUint32(i * 4, h[i]);
  return out;
}
function concatBytes(a, b){ const o = new Uint8Array(a.length + b.length); o.set(a); o.set(b, a.length); return o; }
function hmacSha256(key, msg){
  let k = new Uint8Array(64);
  k.set(key.length > 64 ? sha256(key) : key);
  const ipad = k.map(v => v ^ 0x36), opad = k.map(v => v ^ 0x5c);
  return sha256(concatBytes(opad, sha256(concatBytes(ipad, msg))));
}
const enc = new TextEncoder();
function toHex(u8){ return Array.from(u8, v => v.toString(16).padStart(2, "0")).join(""); }
function fromHex(s){ const o = new Uint8Array(s.length / 2); for(let i = 0; i < o.length; i++) o[i] = parseInt(s.substr(i * 2, 2), 16); return o; }
const KDF_ROUNDS = 2000;
function deriveKey(saltHex, user, pass){
  const salt = enc.encode(saltHex);
  let h = sha256(enc.encode(saltHex + ":" + user + ":" + pass));
  for(let i = 1; i < KDF_ROUNDS; i++) h = sha256(concatBytes(h, salt));
  return h;
}
function randHex(n){ const a = new Uint8Array(n); crypto.getRandomValues(a); return toHex(a); }

// A ordem precisa bater com a numeração do firmware (veja NUM_MODES no .ino)
const fxNames  = ["Cor sólida","Arco-íris","Respirar","Perseguir","Cintilar","Varredura",
                  "Fogo","Meteoro","Scanner","Fogos de artifício","Nascer do sol","Giroflex da polícia"];
const audNames = ["VU (barra)","Espectro","Pulso (graves)","VU do centro","VU por frequência",
                  "Ondas na batida","Cor pelo som"];
const FIRST_AUDIO = fxNames.length;      // 12: a partir daqui os efeitos reagem ao áudio
const modes = fxNames.concat(audNames);
// Cores primárias RGB (vermelho, verde, azul), secundárias CMY (ciano, magenta, amarelo) e branco
const presets = ["#ff0000","#00ff00","#0000ff","#00ffff","#ff00ff","#ffff00","#ffffff"];
let st = {on:1,r:255,g:0,b:120,br:60,mode:0,sp:50,n:32,nmax:512};
let nDirty = false;                      // true enquanto você está digitando a quantidade de LEDs
let nredShown = false;                   // true depois de avisar que o boot reduziu a quantidade de LEDs
let pinDirty = false, pinKey = "";       // pino: true enquanto você escolhe na lista; pinKey = lista de pinos já exibida
let ws = null, pend = {}, lastSend = 0, tm = null, lastUser = 0, gotFirst = false, wsTimer = null, syncTimer = null;

function hex(r,g,b){return "#"+[r,g,b].map(v=>v.toString(16).padStart(2,"0")).join("");}
function rgb(h){return {r:parseInt(h.substr(1,2),16),g:parseInt(h.substr(3,2),16),b:parseInt(h.substr(5,2),16)};}

function render(){
  $("pwr").textContent = st.on ? "Ligado" : "Desligado";
  $("pwr").className = st.on ? "on" : "";
  $("color").value = hex(st.r,st.g,st.b);
  $("br").value = st.br;  $("brv").textContent = st.br + "%";
  $("sp").value = st.sp;  $("spv").textContent = st.sp;
  if(st.n !== undefined){
    $("nledInfo").textContent = st.n + (st.n === 1 ? " LED" : " LEDs");
    if(st.nmax) $("nled").max = st.nmax;
    if(!nDirty) $("nled").value = st.n;
    if(st.nred && !nredShown){
      nredShown = true;
      $("nMsg").textContent = "Atenção: a fita foi limitada a " + st.n + " LEDs porque a memória livre não comportou " + st.nred + ".";
    }
  }
  if(st.pins){
    const key = st.pins.join(",") + "|" + (st.pled === undefined ? "" : st.pled);
    if(key !== pinKey){                      // monta a lista só quando ela muda
      pinKey = key;
      $("pinSel").textContent = "";
      st.pins.forEach(p => {
        const op = document.createElement("option");
        op.value = String(p);
        op.textContent = (st.pled === p) ? "GPIO " + p + " (LED da placa: acende junto com os dados da fita" + ((p === 2 || p === 8) ? "; pino de inicialização" : "") + ")" : (PIN_LABEL[p] || ("GPIO " + p));
        $("pinSel").appendChild(op);
      });
    }
    $("pinInfo").textContent = "GPIO " + st.pin;
    if(!pinDirty) $("pinSel").value = String(st.pin);
  }
  document.querySelectorAll(".m").forEach((b,i)=>b.classList.toggle("sel", i===st.mode));
)rawliteral"
#if DEBUG_TELEMETRY
R"rawliteral(  if(st.up !== undefined) $("diag").textContent = "Placa ligada há " + fmtUp(st.up) + " · último reinício: " + rstText(st.rr);
)rawliteral"
#endif
R"rawliteral(}
)rawliteral"
#if DEBUG_TELEMETRY
R"rawliteral(function fmtUp(s){
  if(s < 90) return s + " s";
  if(s < 5400) return Math.round(s / 60) + " min";
  if(s < 172800) return (s / 3600).toFixed(1) + " h";
  return Math.round(s / 86400) + " dias";
}
function rstText(c){
  const t = {1:"energia ligada", 2:"reset externo", 3:"reinício por software (ex.: atualização OTA)",
             4:"ERRO no programa (crash)", 5:"travamento (watchdog)", 6:"travamento (watchdog de tarefa)",
             7:"travamento (watchdog)", 8:"saída de sono profundo", 9:"QUEDA DE TENSÃO (brownout)", 10:"reset SDIO"};
  return t[c] || ("desconhecido (" + c + ")");
}
)rawliteral"
#endif
R"rawliteral(
// Envio com coalescência: no máximo 1 mensagem a cada ~30 ms, sempre com o valor mais recente
function flush(){
  tm = null;
  if(!ws || ws.readyState !== 1) return;
  const s = new URLSearchParams(pend).toString();
  pend = {};
  if(s){ ws.send(s); lastSend = Date.now(); }
}
function tx(q){
  Object.assign(pend, q);
  lastUser = Date.now();
  const wait = 30 - (Date.now() - lastSend);
  if(wait <= 0) flush(); else if(!tm) tm = setTimeout(flush, wait);
}

// Enquanto você mexe num controle, o estado que chega da placa é ignorado (o slider pularia na sua mão). Como ele pode trazer
// uma mudança feita em outro aparelho ou no botão físico, a página pede o estado atual assim que você para de mexer.
function syncLater(){
  clearTimeout(syncTimer);
  syncTimer = setTimeout(async ()=>{
    if(!auth) return;
    if(Date.now() - lastUser <= 300){ syncLater(); return; }
    const asked = Date.now();
    try{
      const r = await api("/state");
      if(!r.ok) return;
      const j = await r.json();
      if(lastUser > asked){ syncLater(); return; }      // você mexeu de novo enquanto a resposta vinha
      st = j; render();
    }catch(e){}
  }, 350);
}

function connect(){
  clearTimeout(wsTimer);                   // nunca deixa duas conexões abertas ao mesmo tempo
  if(!auth) return;
  dropWs();
  ws = new WebSocket("ws://" + location.hostname + ":81/");
  ws.onopen = ()=>{ $("conn").textContent = "Conectado"; gotFirst = false; ws.send("auth=" + auth.tok); };
  ws.onclose = ()=>{ $("conn").textContent = "Reconectando..."; clearTimeout(wsTimer); wsTimer = setTimeout(connect, 1000); };
  ws.onerror = ()=>{ try{ws.close();}catch(e){} };
  ws.onmessage = e=>{
    try{
      const j = JSON.parse(e.data);
      if(j.err){ authLost(); return; }       // a placa recusou o token da sessão
      if(!gotFirst){                         // 1ª mensagem após conectar = estado atual da placa
        gotFirst = true;
        st = j;
        Object.assign(st, pend);             // preserva o que foi mexido enquanto estava offline
        document.body.classList.remove("loading");
        render();
        flush();
      }else if(Date.now() - lastUser > 300){
        st = j; render();
      }else syncLater();
    }catch(err){}
  };
}

modes.forEach((n,i)=>{
  const b = document.createElement("button");
  b.className = "m"; b.textContent = n;
  b.onclick = ()=>{
    st.mode=i; st.on=1; render(); tx({mode:i,on:1});
    if(i >= FIRST_AUDIO && !an) amsg("Este efeito reage ao som: toque em \"Áudio do PC\" ou \"Microfone\" para começar.");
  };
  (i < FIRST_AUDIO ? $("modes") : $("modesA")).appendChild(b);
});
presets.forEach(c=>{
  const s = document.createElement("span");
  s.style.background = c;
  s.onclick = ()=>{ const v=rgb(c); st.r=v.r; st.g=v.g; st.b=v.b; st.on=1; render(); tx({r:v.r,g:v.g,b:v.b,on:1}); };
  $("sw").appendChild(s);
});

$("pwr").onclick = ()=>{ st.on = st.on ? 0 : 1; render(); tx({on:st.on}); };
$("color").oninput = e=>{
  const v = rgb(e.target.value);
  st.r=v.r; st.g=v.g; st.b=v.b; st.on=1;
  render();                                // escolher uma cor liga a fita: o botão "Ligado" precisa acompanhar
  tx({r:v.r,g:v.g,b:v.b,on:1});
};
$("br").oninput = e=>{ st.br=+e.target.value; $("brv").textContent=st.br+"%"; tx({br:st.br}); };
$("sp").oninput = e=>{ st.sp=+e.target.value; $("spv").textContent=st.sp;     tx({sp:st.sp}); };

// Rótulos dos pinos (os que não aparecem aqui mostram só "GPIO n")
const PIN_LABEL = {0:"GPIO 0 (perto da antena na Super Mini)", 1:"GPIO 1 (perto da antena na Super Mini)", 2:"GPIO 2 (pino de inicialização: com cuidado)",
  8:"GPIO 8 (pino de inicialização: com cuidado)", 20:"GPIO 20 (UART: só com USB CDC ativo)", 21:"GPIO 21 (UART: só com USB CDC ativo)"};
$("pinSel").onchange = () => { pinDirty = true; };
$("bPin").onclick = () => {
  const msg = t => { $("pinMsg").textContent = t; };
  const v = Number($("pinSel").value);
  if(!Number.isInteger(v) || !(st.pins || []).includes(v)){ msg("Escolha um pino da lista."); return; }
  if(v === st.pin){ msg("A fita já está configurada neste pino (GPIO " + v + ")."); return; }
  if(!confirm("A placa vai reiniciar agora. Depois, ligue o fio de dados (DIN) da fita no GPIO " + v + ". Continuar?")) return;
  st.pin = v; pinDirty = false; render();
  tx({pin: v});
  msg("Reiniciando a placa... ligue o fio de dados no GPIO " + v + ". A página reconecta sozinha em alguns segundos.");
};
// Quantidade de LEDs: só vale ao tocar em "Aplicar" (assim números pela metade, enquanto você digita, não chegam à placa)
$("nled").oninput = () => { nDirty = true; };
$("bN").onclick = async () => {
  const msg = t => { $("nMsg").textContent = t; };
  const raw = String($("nled").value).trim();
  const v = Number(raw);
  const max = st.nmax || 512;
  if(raw === "" || !Number.isInteger(v) || v < 1 || v > max){ msg("Digite um número inteiro de 1 a " + max + "."); return; }
  msg("Aplicando...");
  try{
    // a quantidade é pedida por HTTP (e não pelo WebSocket) porque a placa pode RECUSAR por falta de memória, e a resposta diz isso
    const r = await api("/api/leds", {method:"POST", body:new URLSearchParams({n:v})});
    const j = await r.json().catch(() => ({}));
    if(typeof j.nmax === "number") st.nmax = j.nmax;
    if(typeof j.n === "number") st.n = j.n;
    nDirty = false; st.nred = 0; render();
    if(r.ok && j.ok) msg("Pronto: a fita agora tem " + st.n + (st.n === 1 ? " LED." : " LEDs."));
    else if(r.status === 409) msg("Memória insuficiente para " + v + " LEDs. A fita continua com " + st.n + ". O máximo possível agora é " + st.nmax + ".");
    else msg("Não foi possível aplicar a quantidade.");
  }catch(e){ msg("Erro de comunicação com o dispositivo."); }
};

// ---------------------------- Áudio / VU ----------------------------
const NB = 16;
let actx = null, an = null, astream = null, wk = null, wlock = null, audioTry = 0;
let tBuf = null, fBuf = null, edges = [], sens = 50;
let nf = -62, gateOpen = false, lvPeak = -30, bPeak = -45, lastT = 0, lastInfo = 0, abase = "";

function amsg(t){ $("amsg").textContent = t; }

function setupEdges(sr, nbins){
  const fmin = 40, fmax = Math.min(16000, sr / 2 * 0.95);
  edges = [];
  for(let i = 0; i <= NB; i++){
    const f = fmin * Math.pow(fmax / fmin, i / NB);
    edges.push(Math.max(1, Math.round(f / (sr / 2) * nbins)));
  }
}

// ---- Detecção de batida (nos graves): subida rápida + acima da média recente + intervalo mínimo ----
let ATT_DB = 4.0;               // subida mínima em relação ao menor valor dos últimos ~100 ms (dB)
let REL_DB = 2.5;               // e quanto precisa estar acima da média recente (dB)
const BEAT_MIN_GAP = 260;       // intervalo mínimo entre batidas (ms): até ~230 BPM
let bassAvg = null, bassHist = [0, 0, 0, 0], lastBeat = -1e9;
function beatReset(){ bassAvg = null; }
// bassDb: nível dos graves em dB; nowMs: relógio em ms; dt: segundos desde a última chamada.
// Devolve 0 (sem batida) ou 1..255 (força da batida).
function beatStep(bassDb, nowMs, dt){
  if(bassAvg === null){ bassAvg = bassDb; bassHist = [bassDb, bassDb, bassDb, bassDb]; return 0; }
  const recentMin = Math.min(bassHist[0], bassHist[1], bassHist[2], bassHist[3]);
  const att = bassDb - recentMin, rel = bassDb - bassAvg;
  let out = 0;
  if(att > ATT_DB && rel > REL_DB && bassDb >= bassHist[3] && nowMs - lastBeat > BEAT_MIN_GAP){
    out = 1 + Math.round(Math.min(1, rel / 12) * 254);
    lastBeat = nowMs;
  }
  bassHist.shift(); bassHist.push(bassDb);
  bassAvg += (bassDb - bassAvg) * (1 - Math.exp(-dt / 1.2));
  return out;
}

function audioTick(){
  if(!an) return;
  const now = performance.now();
  const dt = Math.min(0.2, (now - lastT) / 1000);
  lastT = now;

  // Nível geral em dBFS, com amostras float (sem o piso de quantização de 8 bits)
  an.getFloatTimeDomainData(tBuf);
  let sum = 0;
  for(let i = 0; i < tBuf.length; i++) sum += tBuf[i] * tBuf[i];
  const db = 20 * Math.log10(Math.sqrt(sum / tBuf.length) + 1e-9);

  // Piso de ruído adaptativo: acompanha quedas na hora e sobe só 0,1 dB/s
  nf = (db < nf) ? db : nf + 0.1 * dt;
  nf = Math.min(-50, Math.max(-75, nf));
  const gate = nf + 8;                                   // porta de ruído: 8 dB acima do piso
  if(!gateOpen && db > gate + 2) gateOpen = true;        // histerese de +-2 dB
  else if(gateOpen && db < gate - 2) gateOpen = false;

  const auto = $("auto").checked;
  const sensDb = (sens - 50) * 0.5;                      // slider: +-25 dB
  const out = new Uint8Array(NB + 2);       // [0] nível, [1..16] bandas, [17] batida
  let ref = 0;

  // Referência de pico (AGC): sobe na hora, cai 2 dB/s
  lvPeak = Math.min(0, Math.max(gate + 15, db, lvPeak - 2 * dt));
  ref = (auto ? lvPeak : -8) - sensDb;

  if(gateOpen){
    // Escala de 35 dB abaixo da referência até a referência
    out[0] = Math.round(Math.min(1, Math.max(0, (db - (ref - 35)) / 35)) * 255);

    an.getFloatFrequencyData(fBuf);
    const bdb = new Array(NB);
    let mxb = -200;
    for(let b = 0; b < NB; b++){
      const lo = edges[b], hi = Math.max(edges[b + 1], lo + 1);
      let m = -200;
      for(let k = lo; k < hi && k < fBuf.length; k++) if(fBuf[k] > m) m = fBuf[k];
      m += b * 0.5;                                      // compensa a queda natural dos agudos
      bdb[b] = m;
      if(m > mxb) mxb = m;
    }
    bPeak = Math.min(0, Math.max(-75, mxb, bPeak - 2 * dt));
    const bref = (auto ? bPeak : -30) - sensDb;
    for(let b = 0; b < NB; b++)
      out[b + 1] = Math.round(Math.min(1, Math.max(0, (bdb[b] - (bref - 40)) / 40)) * 255);
    // Batida: o slider de sensibilidade também ajusta o limiar (mais sensível = detecta batidas mais fracas)
    ATT_DB = 4.0 - sensDb * 0.04;
    out[NB + 1] = beatStep((bdb[0] + bdb[1] + bdb[2] + bdb[3]) / 4, now, dt);
  }else{
    bPeak = Math.max(-75, bPeak - 2 * dt);
    beatReset();
  }

  $("vu").style.width = (out[0] / 255 * 100) + "%";
)rawliteral"
#if DEBUG_TELEMETRY
R"rawliteral(  if(now - lastInfo > 500){
    lastInfo = now;
    $("astat").textContent = abase + (auto && gateOpen ? " · ref " + Math.round(ref) + " dB" : "");
  }
)rawliteral"
#endif
R"rawliteral(  if(st.mode >= FIRST_AUDIO && ws && ws.readyState === 1 && ws.bufferedAmount < 2000) ws.send(out);
}

function stopAudio(){
  audioTry++;                              // cancela uma captura que ainda esteja esperando a permissão
  if(wk){ wk.terminate(); wk = null; }
  if(wlock){ wlock.release().catch(()=>{}); wlock = null; }
  if(astream){ astream.getTracks().forEach(t => t.stop()); astream = null; }
  if(actx){ try{ actx.close(); }catch(e){} actx = null; }
  an = null;
  $("vu").style.width = "0%";
  $("astat").textContent = "Parado";
}

// Evita que a tela do celular apague durante a captura (o Chrome perderia o microfone). O navegador solta a trava sozinho quando
// a página sai da tela, por isso ela é pedida de novo quando a página volta.
async function keepAwake(){
  const mine = audioTry;
  const held = () => wlock && !wlock.released;
  if(!navigator.wakeLock || !an || held()) return;
  try{
    const l = await navigator.wakeLock.request("screen");
    if(mine !== audioTry || held()){ l.release().catch(()=>{}); return; }    // a captura parou, ou já há uma trava, nesse meio-tempo
    wlock = l;
  }catch(e){}
}
document.addEventListener("visibilitychange", () => { if(!document.hidden) keepAwake(); });

async function startAudio(kind){
  if(!navigator.mediaDevices){
    amsg("O Chrome só libera áudio em páginas seguras (HTTPS). Para liberar esta página: abra chrome://flags/#unsafely-treat-insecure-origin-as-secure, adicione " +
         location.origin + " na caixa de texto, mude para Enabled e reinicie o Chrome.");
    return;
  }
  stopAudio();
  const mine = audioTry;
  amsg("");
  const raw = {echoCancellation:false, noiseSuppression:false, autoGainControl:false};
  try{
    let s;
    if(kind === "screen"){
      if(!navigator.mediaDevices.getDisplayMedia){ amsg("Este navegador não permite capturar o áudio do aparelho. Use o botão Microfone."); return; }
      s = await navigator.mediaDevices.getDisplayMedia({video:{frameRate:1}, audio:raw});
    }else{
      s = await navigator.mediaDevices.getUserMedia({audio:raw});
    }
    // Depois de cada "await": se "mine" mudou, você tocou em outro botão nesse meio-tempo e esta captura não vale mais
    if(mine !== audioTry){ s.getTracks().forEach(t => t.stop()); return; }
    if(s.getAudioTracks().length === 0){
      s.getTracks().forEach(t => t.stop());
      amsg("Nenhum áudio foi compartilhado. Na janela do Chrome, escolha uma guia (ou a tela inteira) e marque a opção de compartilhar o áudio.");
      return;
    }
    astream = s;
    s.getAudioTracks()[0].onended = stopAudio;

    actx = new (window.AudioContext || window.webkitAudioContext)();
    await actx.resume();
    if(mine !== audioTry) return;          // o stopAudio() que mudou "audioTry" já encerrou esta captura e este contexto
    const src = actx.createMediaStreamSource(new MediaStream(s.getAudioTracks()));
    an = actx.createAnalyser();
    an.fftSize = 1024;
    an.smoothingTimeConstant = 0.4;
    src.connect(an);
    tBuf = new Float32Array(an.fftSize);
    fBuf = new Float32Array(an.frequencyBinCount);
    setupEdges(actx.sampleRate, an.frequencyBinCount);
    nf = -62; gateOpen = false; lvPeak = -30; bPeak = -45; lastT = performance.now(); lastInfo = 0;

    // Relógio num Worker: não é desacelerado quando a guia fica em segundo plano
    const blob = new Blob(["setInterval(function(){postMessage(0)},25)"], {type:"text/javascript"});
    const url = URL.createObjectURL(blob);
    wk = new Worker(url);
    URL.revokeObjectURL(url);
    wk.onmessage = audioTick;

    abase = kind === "screen" ? "Capturando áudio" : "Microfone ativo";
    $("astat").textContent = abase;
    keepAwake();
    if(st.mode < FIRST_AUDIO){ st.mode = FIRST_AUDIO; st.on = 1; render(); tx({mode:FIRST_AUDIO, on:1}); }
  }catch(e){
    if(mine !== audioTry) return;
    stopAudio();
    if(window.console) console.log("áudio:", e);
    const n = e && e.name;
    amsg(n === "NotAllowedError" || n === "SecurityError" ? "A permissão para usar o áudio foi negada. Permita o acesso nas configurações do navegador e tente de novo."
       : n === "NotFoundError" ? "Nenhum microfone foi encontrado neste aparelho."
       : "Não foi possível iniciar o áudio. Confira as permissões do navegador e tente de novo.");
  }
}

$("bScr").onclick = () => startAudio("screen");
$("bMic").onclick = () => startAudio("mic");
$("bStop").onclick = stopAudio;
// Preferências desta página (ficam neste navegador): ganho automático e sensibilidade
const PKEY = "led_prefs";
function savePrefs(){
  try{ localStorage.setItem(PKEY, JSON.stringify({auto:$("auto").checked, sens:sens})); }catch(e){}
}
function loadPrefs(){
  try{
    const p = JSON.parse(localStorage.getItem(PKEY) || "{}");
    if(typeof p.auto === "boolean") $("auto").checked = p.auto;
    if(typeof p.sens === "number" && p.sens >= 0 && p.sens <= 100){
      sens = p.sens; $("se").value = sens; $("sev").textContent = sens;
    }
  }catch(e){}
}
$("se").oninput = e => { sens = +e.target.value; $("sev").textContent = sens; savePrefs(); };
$("auto").onchange = savePrefs;
loadPrefs();

if(!navigator.mediaDevices){
  amsg("Para usar a música, o Chrome precisa liberar esta página: abra chrome://flags/#unsafely-treat-insecure-origin-as-secure, adicione " +
       location.origin + ", mude para Enabled e reinicie o Chrome.");
}else if(!navigator.mediaDevices.getDisplayMedia){
  $("bScr").disabled = true;
  amsg("Neste aparelho só o microfone está disponível (o Android não captura o áudio interno).");
}

// ---------------------------- Login / sessão ----------------------------
let auth = null;                       // {u, k (chave derivada, em hex), tok, rem}
const AKEY = "led_auth";

function saveAuth(){
  try{ localStorage.removeItem(AKEY); sessionStorage.removeItem(AKEY); }catch(e){}
  try{ (auth.rem ? localStorage : sessionStorage).setItem(AKEY, JSON.stringify(auth)); }catch(e){}
}
function loadAuth(){
  try{ const s = localStorage.getItem(AKEY) || sessionStorage.getItem(AKEY); if(s) return JSON.parse(s); }catch(e){}
  return null;
}
function clearAuth(){
  auth = null;
  try{ localStorage.removeItem(AKEY); sessionStorage.removeItem(AKEY); }catch(e){}
}
function dropWs(){ clearTimeout(wsTimer); if(ws){ ws.onclose = null; try{ ws.close(); }catch(e){} ws = null; } }

function showLogin(msg){
  stopAudio();
  dropWs();
  document.body.classList.remove("loading");
  document.body.classList.add("anon");
  $("lerr").textContent = msg || "";
  clearInterval(netTimer);
}

function api(path, opts){
  opts = opts || {};
  opts.headers = Object.assign({"X-Auth": auth ? auth.tok : ""}, opts.headers || {});
  opts.cache = "no-store";
  return fetch(path, opts);
}

// Desafio-resposta: a senha nunca sai do aparelho; só vai a prova HMAC(chave, nonce) de uso único.
async function challengeLogin(u, getKey){
  const r = await fetch("/api/challenge", {cache:"no-store"});
  if(r.status === 429){ const j = await r.json(); return {ok:false, wait:j.wait}; }
  const c = await r.json();
  const k = getKey(c.salt);
  const resp = toHex(hmacSha256(k, enc.encode(c.nonce)));
  const q = new URLSearchParams({u:u, n:c.nonce, r:resp});
  const r2 = await fetch("/api/login?" + q, {cache:"no-store"});
  const j2 = await r2.json().catch(()=>({}));
  if(r2.ok && j2.ok) return {ok:true, tok:j2.t, k:toHex(k)};
  return {ok:false, wait:j2.wait || 0, err:j2.err};
}

async function tryLogin(){
  const u = $("lu").value.trim(), p = $("lp").value;
  if(!u || !p){ $("lerr").textContent = "Informe usuário e senha."; return; }
  $("lbtn").disabled = true;
  $("lerr").textContent = "Entrando...";
  try{
    const kf = salt => deriveKey(salt, u, p);
    let res = await challengeLogin(u, kf);
    if(!res.ok && res.err === "nonce") res = await challengeLogin(u, kf);
    if(res.ok){
      auth = {u:u, k:res.k, tok:res.tok, rem:$("lrem").checked};
      saveAuth();
      $("lp").value = "";
      enterApp();
    }else if(res.wait){
      $("lerr").textContent = "Muitas tentativas. Aguarde " + res.wait + " s.";
    }else{
      $("lerr").textContent = "Usuário ou senha incorretos.";
    }
  }catch(e){
    $("lerr").textContent = "Não foi possível falar com o dispositivo.";
  }
  $("lbtn").disabled = false;
}

// Renova a sessão (ex.: depois que a placa reiniciou) usando a chave guardada, sem pedir a senha.
// Devolve "ok", "denied" (a placa recusou a chave: a senha mudou) ou "retry" (rede fora do ar, desafio vencido ou login bloqueado
// por alguns segundos). Só "denied" apaga o login salvo: uma falha passageira não pode obrigar você a digitar a senha de novo.
async function relogin(){
  if(!auth || !auth.k) return "denied";
  try{
    const res = await challengeLogin(auth.u, () => fromHex(auth.k));
    if(!auth) return "denied";                                // você saiu da conta enquanto a resposta vinha
    if(res.ok){ auth.tok = res.tok; saveAuth(); return "ok"; }
    return (res.wait || res.err === "nonce") ? "retry" : "denied";
  }catch(e){}
  return "retry";
}

async function enterApp(){
  document.body.classList.remove("anon");
  document.body.classList.add("loading");
  $("whoami").textContent = auth.u;
  let r = null;
  try{ r = await api("/state"); }catch(e){}
  if(r && r.status === 401){
    const res = await relogin();
    if(res === "ok"){ try{ r = await api("/state"); }catch(e){ r = null; } }
    else if(res === "denied"){ clearAuth(); showLogin("Sessão expirada. Entre novamente."); return; }
    // "retry": segue adiante; o WebSocket continua tentando até a placa responder
  }
  if(r && r.ok){
    st = await r.json();
    document.body.classList.remove("loading");
    render();
  }
  refreshNet();
  clearInterval(netTimer);
  netTimer = setInterval(() => { if(!document.hidden) refreshNet(); }, 30000);
  connect();
}

async function authLost(){
  dropWs();
  const res = await relogin();
  if(res === "ok") connect();
  else if(res === "denied"){ clearAuth(); showLogin("Sessão expirada. Entre novamente."); }
  else { $("conn").textContent = "Reconectando..."; wsTimer = setTimeout(connect, 3000); }
}

$("lbtn").onclick = tryLogin;
$("lu").onkeydown = $("lp").onkeydown = e => { if(e.key === "Enter") tryLogin(); };

$("bOut").onclick = async ()=>{
  try{ await api("/api/logout", {method:"POST"}); }catch(e){}
  clearAuth();
  showLogin("");
};

$("bPw").onclick = async ()=>{
  const msg = t => { $("pwmsg").textContent = t; };
  const p0 = $("cp0").value, p1 = $("cp1").value, p2 = $("cp2").value;
  const nu = $("cu").value.trim() || auth.u;
  if(!p0){ msg("Digite a senha atual."); return; }
  if(p1.length < 6){ msg("A nova senha precisa ter pelo menos 6 caracteres."); return; }
  if(p1 !== p2){ msg("As senhas novas não conferem."); return; }
  if(!/^[A-Za-z0-9_.@-]{1,24}$/.test(nu)){ msg("Usuário: até 24 caracteres (letras, números e _ . @ -)."); return; }
  msg("Salvando...");
  try{
    const r = await fetch("/api/challenge", {cache:"no-store"});
    if(r.status === 429){ msg("Muitas tentativas. Aguarde um pouco."); return; }
    const c = await r.json();
    const kCur = deriveKey(c.salt, auth.u, p0);
    const ns = randHex(16);
    const kNew = deriveKey(ns, nu, p1);
    // a chave nova vai cifrada com a chave atual (veja authChangePassword no firmware)
    const ks = hmacSha256(kCur, enc.encode("key-enc|" + c.nonce));
    const ct = toHex(kNew.map((v, i) => v ^ ks[i]));
    const proof = toHex(hmacSha256(kCur, enc.encode("passwd|" + c.nonce + "|" + nu + "|" + ns + "|" + ct)));
    const body = new URLSearchParams({n:c.nonce, r:proof, nu:nu, ns:ns, c:ct});
    const r2 = await api("/api/passwd", {method:"POST", body:body});
    if(r2.ok){
      auth.u = nu; auth.k = toHex(kNew); saveAuth();
      $("whoami").textContent = nu;
      ["cp0","cu","cp1","cp2"].forEach(id => { $(id).value = ""; });
      msg("Senha alterada. Os outros aparelhos precisarão entrar de novo.");
    }else if(r2.status === 401){ msg("Senha atual incorreta."); }
    else if(r2.status === 429){ msg("Muitas tentativas. Aguarde um pouco."); }
    else{ msg("Não foi possível alterar a senha."); }
  }catch(e){ msg("Erro de comunicação com o dispositivo."); }
};

// ---------------------------- Wi-Fi: escolher uma rede e conectar ----------------------------
const sleepMs = ms => new Promise(r => setTimeout(r, ms));
let selHex = null, netTimer = null, apName = "", powBusy = false, powTimer = null;
let powDirty = false;                    // true enquanto você escolhe uma potência na lista e ainda não tocou em "Testar"

// Nome de rede = bytes quaisquer. Chega em hexadecimal e é mostrado SEMPRE como texto (textContent),
// nunca como HTML: o nome de uma rede vizinha é conteúdo que qualquer pessoa pode escolher.
function ssidText(hex){
  try{ return new TextDecoder("utf-8").decode(fromHex(hex || "")); }catch(e){ return ""; }
}

// Cifra "nome + senha" com a chave do login e o nonce de uso único (a senha do Wi-Fi não trafega em claro)
function wifiEncrypt(K, nonce, ssid, pass){
  const pt = new Uint8Array(2 + ssid.length + pass.length);
  pt[0] = ssid.length; pt.set(ssid, 1); pt[1 + ssid.length] = pass.length; pt.set(pass, 2 + ssid.length);
  const ct = new Uint8Array(pt.length);
  for(let i = 0; i * 32 < pt.length; i++){
    const ks = hmacSha256(K, enc.encode("wifi-enc|" + nonce + "|" + i));
    for(let j = 0; j < 32 && i * 32 + j < pt.length; j++) ct[i * 32 + j] = pt[i * 32 + j] ^ ks[j];
  }
  const c = toHex(ct);
  return { c: c, t: toHex(hmacSha256(K, enc.encode("wifi-mac|" + nonce + "|" + c))) };
}

function updateNet(s){
  apName = ssidText(s.aph);
  const name = ssidText(s.h);
  let top, card;
  if(s.sta){
    top = "Roteador: " + name + " · IP " + s.ip;
    card = "Conectado a: " + name + "\nIP atribuído pelo roteador: " + s.ip + "\nSinal: " + s.rssi + " dBm\n" +
           (s.saved ? "Rede salva pela página." : "Rede definida no código.");
  }else if(s.state === "connecting"){
    top = "Conectando a " + name + "...";
    card = "Conectando a: " + name + "...";
  }else{
    top = "Sem conexão com um roteador · acesso direto: " + s.apip + " (Wi-Fi " + apName + ")";
    card = "Sem conexão com um roteador.";
  }
  card += "\nWi-Fi próprio da placa: " + apName + " (" + s.apip + ")" + (s.apch ? " · canal " + s.apch : "") + (s.apn !== undefined ? " · " + s.apn + " aparelho(s) conectado(s)" : "");
  if(s.apn > 0 && s.apr) card += "\nSinal do seu aparelho, medido pela placa: " + s.apr + " dBm";
  if(s.txq){
    card += "\nPotência do Wi-Fi: " + (s.txq / 4).toString().replace(".", ",") + " dBm";
    if(!powBusy && !powDirty) $("wfPow").value = String(s.txq);
  }
  if(s.txauto) card += "\nA placa reduziu a potência sozinha por causa de quedas de tensão (reinício por brownout). Use uma fonte/cabo melhores ou ajuste abaixo.";
  $("netinfo").textContent = top;
  $("wfStat").textContent = card;
}
async function refreshNet(){
  if(!auth) return;
  try{ const r = await api("/api/wifi/status"); if(r.ok) updateNet(await r.json()); }catch(e){}
}
function failText(code){
  const t = {1: "A rede não foi encontrada (fora do alcance ou só 5 GHz).",
             2: "Não foi possível entrar: a senha provavelmente está incorreta.",
             3: "Tempo esgotado sem conseguir conectar."};
  return (t[code] || "Não foi possível conectar.") + " A placa voltou para a rede anterior.";
}
function sigLabel(r){ return r >= -60 ? "sinal forte" : (r >= -75 ? "sinal médio" : "sinal fraco"); }

$("wfShow").onchange = () => { $("wfPass").type = $("wfShow").checked ? "text" : "password"; };
$("wfSsid").oninput = () => { selHex = null; };            // digitou o nome na mão: vale o que foi digitado

$("bScan").onclick = async ()=>{
  const msg = t => { $("wfMsg").textContent = t; };
  const list = $("wfList");
  list.textContent = "";
  msg("Procurando redes... a página pode demorar alguns segundos para responder.");
  try{
    let r = await api("/api/wifi/scan", {method:"POST"});
    if(r.status === 409){ msg("A placa está conectando a uma rede. Aguarde terminar."); return; }
    if(!r.ok){ msg("Não foi possível iniciar a busca."); return; }
    for(let i = 0; i < 25; i++){
      await sleepMs(1000);
      r = await api("/api/wifi/scan");
      if(!r.ok) continue;
      const j = await r.json();
      if(j.state !== "done") continue;
      if(!j.nets.length){ msg("Nenhuma rede encontrada. Se a sua é oculta, digite o nome abaixo."); return; }
      j.nets.forEach(n => {
        const name = ssidText(n.h) || "(nome ilegível)";
        const b = document.createElement("button");
        b.className = "wn";
        const a = document.createElement("span"); a.className = "nm"; a.textContent = name;
        const c = document.createElement("span"); c.className = "inf"; c.textContent = sigLabel(n.r) + " · " + (n.s ? "protegida" : "aberta");
        b.appendChild(a); b.appendChild(c);
        b.onclick = () => {
          selHex = n.h;
          $("wfSsid").value = ssidText(n.h);
          $("wfPass").value = "";
          $("wfPass").placeholder = n.s ? "Senha da rede" : "Rede aberta: deixe a senha vazia";
          Array.from(list.children).forEach(x => x.classList.remove("sel"));
          b.classList.add("sel");
        };
        list.appendChild(b);
      });
      msg(j.nets.length + " rede(s) encontrada(s). Toque numa para escolher.");
      return;
    }
    msg("A busca demorou demais. Tente de novo.");
  }catch(e){ msg("Erro de comunicação com o dispositivo."); }
};

$("bWf").onclick = async ()=>{
  const msg = t => { $("wfMsg").textContent = t; };
  const ssid = selHex ? fromHex(selHex) : enc.encode($("wfSsid").value);
  const pass = enc.encode($("wfPass").value);
  if(ssid.length < 1 || ssid.length > 32){ msg("O nome da rede precisa ter de 1 a 32 bytes (letras com acento ocupam mais de 1)."); return; }
  if(pass.length !== 0 && (pass.length < 8 || pass.length > 64)){ msg("A senha precisa ter de 8 a 64 caracteres (ou ficar vazia, se a rede for aberta)."); return; }
  if(ssid.includes(0) || pass.includes(0)){ msg("O nome e a senha não podem conter o caractere nulo."); return; }
  msg("Enviando...");
  try{
    const r = await fetch("/api/challenge", {cache:"no-store"});
    if(r.status === 429){ msg("Muitas tentativas. Aguarde um pouco."); return; }
    const ch = await r.json();
    const p = wifiEncrypt(fromHex(auth.k), ch.nonce, ssid, pass);
    const r2 = await api("/api/wifi/connect", {method:"POST", body:new URLSearchParams({n:ch.nonce, c:p.c, t:p.t})});
    if(r2.status === 401){ msg("Não autorizado. Entre de novo na conta e tente outra vez."); return; }
    if(r2.status === 409){ msg("Já existe uma conexão em andamento. Aguarde terminar."); return; }
    if(r2.status === 429){ msg("Muitas tentativas. Aguarde um pouco."); return; }
    if(!r2.ok){ msg("Dados recusados pela placa. Confira o nome e a senha."); return; }
    $("wfPass").value = "";
    msg("Conectando a " + ssidText(toHex(ssid)) + "... (até 20 segundos)");
    let fails = 0;
    for(let i = 0; i < 30; i++){
      await sleepMs(1000);
      try{
        const rs = await api("/api/wifi/status");
        const s = await rs.json();
        fails = 0;
        updateNet(s);
        if(s.state === "ok"){ msg("Conectado! IP atribuído pelo roteador: " + s.ip); return; }
        if(s.state === "fail"){ msg(failText(s.fail)); return; }
      }catch(e){
        if(++fails >= 5){
          msg("A página perdeu o contato com a placa. Se você estava acessando pela rede da sua casa, é normal: a placa mudou de rede. Conecte-se ao Wi-Fi \"" + (apName || "da placa") + "\" e abra o endereço 192.168.4.1 para ver o novo IP.");
          return;
        }
      }
    }
    msg("A placa não respondeu a tempo. Veja o estado acima.");
  }catch(e){ msg("Erro de comunicação com o dispositivo."); }
};

$("bWfForget").onclick = async ()=>{
  const msg = t => { $("wfMsg").textContent = t; };
  if(!confirm("Esquecer a rede salva? A placa deixará de se conectar a ela.")) return;
  try{
    const r = await api("/api/wifi/forget", {method:"POST"});
    msg(r.ok ? "Rede esquecida." : "Não foi possível esquecer a rede.");
    refreshNet();
  }catch(e){ msg("Erro de comunicação com o dispositivo."); }
};

// ---- Potência do Wi-Fi: testa por 25 s e só fica se você confirmar ----
[[34, "8,5 dBm: mínima (esquenta menos, sinal mais fraco)"], [44, "11 dBm"], [52, "13 dBm"], [60, "15 dBm"], [68, "17 dBm"],
 [78, "19,5 dBm: máxima (sinal mais forte, esquenta mais)"]].forEach(o => {
  const op = document.createElement("option");
  op.value = String(o[0]); op.textContent = o[1];
  $("wfPow").appendChild(op);
});
$("wfPow").onchange = () => { powDirty = true; };
$("bPow").onclick = async ()=>{
  const msg = t => { $("powMsg").textContent = t; };
  try{
    const r = await api("/api/wifi/power", {method:"POST", body:new URLSearchParams({q:$("wfPow").value})});
    if(!r.ok){ msg("A placa recusou esse valor."); return; }
    const j = await r.json();
    let left = j.sec;
    powBusy = true; powDirty = false;
    $("bPowKeep").style.display = "block";
    clearInterval(powTimer);
    const tick = () => {
      msg("Testando " + (j.q / 4).toString().replace(".", ",") + " dBm. Se a página continuar boa, toque em \"Manter\". Sem confirmação, a placa volta sozinha ao valor anterior em " + left + " s.");
      if(left-- <= 0){
        clearInterval(powTimer); powBusy = false; $("bPowKeep").style.display = "none";
        msg("Tempo esgotado: a placa voltou à potência anterior.");
        refreshNet();
      }
    };
    tick();
    powTimer = setInterval(tick, 1000);
  }catch(e){ msg("Erro de comunicação com o dispositivo."); }
};
$("bPowKeep").onclick = async ()=>{
  const msg = t => { $("powMsg").textContent = t; };
  try{
    const r = await api("/api/wifi/power/keep", {method:"POST"});
    clearInterval(powTimer); powBusy = false; $("bPowKeep").style.display = "none";
    msg(r.ok ? "Potência mantida e salva." : "Não deu para confirmar: a placa já voltou à potência anterior.");
    refreshNet();
  }catch(e){ msg("Erro de comunicação. Se você não confirmar, a placa volta sozinha à potência anterior."); }
};

)rawliteral"
#if DEBUG_TELEMETRY
R"rawliteral(// ---------------------------- Recursos da placa ----------------------------
function kb(n){ return Math.round(n / 1024) + " KB"; }
$("bInfo").onclick = async ()=>{
  const out = t => { $("info").textContent = t; };
  out("Consultando...");
  try{
    let r = await api("/api/info");
    if(r.status === 401){ if(await relogin() === "ok") r = await api("/api/info"); }
    if(!r.ok){ out("Não foi possível obter as informações."); return; }
    const j = await r.json();
    const pctProg = j.sketchSpace ? Math.round(j.sketch / j.sketchSpace * 100) : 0;
    const cpu = j.frameMs ? (j.frameUs / (j.frameMs * 1000) * 100) : 0;
    out("Memória (RAM): " + kb(j.heap) + " livres de " + kb(j.heapSize) +
        "\nMenor valor livre já visto: " + kb(j.heapMin) + " · maior bloco: " + kb(j.heapMax) +
        "\nPrograma: " + kb(j.sketch) + " de " + kb(j.sketchSpace) + " (" + pctProg + "% usado) · restam " + kb(j.sketchSpace - j.sketch) +
        "\nFlash do chip: " + (j.flash / 1048576).toFixed(0) + " MB" +
        "\nCPU: " + j.cpu + " MHz · desenhar um quadro leva " + j.frameUs + " µs (" + cpu.toFixed(1) + "% do intervalo de " + j.frameMs + " ms)" +
        "\nTemperatura do chip: " + (j.temp ? j.temp.toFixed(1) + " °C (sensor interno, valor aproximado)" : "indisponível") +
        "\nWi-Fi: " + (j.rssi ? "sinal " + j.rssi + " dBm na sua rede" : "sem conexão com a sua rede (só modo AP)") +
        " · potência de transmissão " + (j.txp / 4).toFixed(1) + " dBm" +
        "\nEconomia de energia do Wi-Fi: " + (j.lowLat ? "desligada (baixa latência)" : "ligada"));
  }catch(e){ out("Erro de comunicação com o dispositivo."); }
};

)rawliteral"
#endif
R"rawliteral(// ---------------------------- Início ----------------------------
// Reaplica os valores da placa depois que a página terminou de carregar (garante que nada do
// navegador sobrescreva os sliders)
window.addEventListener("load", () => { if(!document.body.classList.contains("loading")) render(); });
render();
const saved = loadAuth();
if(saved && saved.tok){ auth = saved; enterApp(); }
else { showLogin(""); }
</script>
</body>
</html>
)rawliteral";

// ---------------------------- Velocidade dos efeitos e suavização do áudio ----------------------------

// Passos por segundo, com escala exponencial: cada ponto do slider muda a
// velocidade pela mesma proporção, o que o olho percebe como linear.
float stepRate() {
  return RATE_MIN * powf(RATE_MAX / RATE_MIN, (st.sp - 1) / 99.0f);
}

// Suaviza os dados de áudio: subida instantânea, queda gradual (como um VU real)
void updateAudio(float dt) {
  unsigned long now = millis();
  bool fresh = (now - lastAudioMs) < 600;   // sem dados há 0,6 s -> apaga suavemente
  float fall = 450.0f * dt;

  float t = fresh ? audioT : 0;
  if (t > lvl) lvl = t;
  else { lvl -= fall; if (lvl < t) lvl = t; }

  for (int b = 0; b < NUM_BANDS; b++) {
    float tb = fresh ? bandsT[b] : 0;
    if (tb > bandSm[b]) bandSm[b] = tb;
    else { bandSm[b] -= fall; if (bandSm[b] < tb) bandSm[b] = tb; }
  }

  if (lvl >= peak) { peak = lvl; peakHold = now + 350; }
  else if (now > peakHold) { peak -= 120.0f * dt; if (peak < lvl) peak = lvl; }
}

// ===== FX_MODULE_BEGIN =====
// ---------------------------- Efeitos ----------------------------
// Fogo, Meteoro, Scanner, Fogos de artifício, Nascer do sol, Giroflex da polícia; VU do centro, VU por frequência, Ondas na batida, Cor pelo som.
// (Fogo e Giroflex têm opções na seção CONFIGURAÇÕES: FIRE_* e POLICE_*.)
// A quantidade de LEDs (numLeds) é escolhida na página e pode mudar com a fita ligada. Tudo o que se MOVE ao longo da fita
// é escalado por gLenScale = numLeds / 32 (32 = tamanho de referência): uma varredura leva o mesmo tempo numa fita curta
// ou longa, e o tamanho de caudas, faíscas e ondas acompanha o comprimento.
#define MAX_SPARKS     64
#define MAX_PULSES     8

static uint32_t gScale16  = 65536;                          // brilho atual em ponto fixo: 65536 = 100% (já com gama)
float           gDt       = 0.01f;                          // duração do quadro atual, em segundos
float           gLenScale = DEFAULT_LEDS / 32.0f;           // numLeds / 32
uint32_t        gFrameUs  = (uint32_t)FRAME_MS * 1000UL;    // intervalo entre quadros (cresce em fitas muito longas)

// Brilho do slider (0-100) -> escala em ponto fixo. Curva: piso visível em 1% + gama acima disso.
static uint32_t cachedScale16 = 0;
static int      cachedBr      = -1;
static uint32_t briScale16() {
  if (st.br != cachedBr) {                       // só recalcula quando o slider muda (powf é lento sem FPU)
    cachedBr = st.br;
    if (st.br == 0) {
      cachedScale16 = 0;                         // 0% = apagado de verdade
    } else {
      float x    = st.br / 100.0f;
      float lim  = BRIGHTNESS_LIMIT / 255.0f;    // teto de brilho configurado
      float minS = BRIGHTNESS_MIN_LEVEL / 255.0f;
      if (minS > lim) minS = lim;
      float v = minS + (lim - minS) * powf(x, BRIGHTNESS_GAMMA);
      cachedScale16 = (uint32_t)(v * 65536.0f + 0.5f);
    }
  }
  return cachedScale16;
}

// Dithering temporal: o resto da conta (parte fracionária) de cada canal é somado no quadro seguinte.
// Em média o LED recebe exatamente valor*brilho, mesmo quando isso é, por exemplo, 0,47 de um nível.
static uint16_t dErr[MAX_LEDS][3];
static void ditherInit() {
  for (int i = 0; i < MAX_LEDS; i++) for (int c = 0; c < 3; c++) dErr[i][c] = 0x8000;   // começa arredondando ao mais próximo
}
static inline uint8_t ditherCh(int i, int c, uint8_t v) {
  uint32_t t = (uint32_t)v * gScale16 + dErr[i][c];
  dErr[i][c] = (uint16_t)(t & 0xFFFF);
  uint32_t o = t >> 16;
  return o > 255 ? 255 : (uint8_t)o;
}
static void putPx(int i, uint8_t r, uint8_t g, uint8_t b) {
  strip->setPixelColor(i, ditherCh(i, 0, r), ditherCh(i, 1, g), ditherCh(i, 2, b));
}

// "Tempo da animação": o slider de velocidade acelera/desacelera as simulações físicas. O limite evita saltos depois de um quadro
// atrasado; 0,12 ainda deixa passar a velocidade máxima com 512 LEDs (quadro de 23,5 ms x 5 = 0,117).
static float simDt() {
  float d = gDt * (stepRate() / 30.0f);
  return d > 0.12f ? 0.12f : d;
}
static inline uint8_t clamp8(float v) { return v <= 0.0f ? 0 : (v >= 255.0f ? 255 : (uint8_t)v); }

// Números aleatórios dos efeitos (xorshift32). O random() do Arduino-ESP32 lê o gerador de hardware e faz uma divisão a cada
// chamada, e o Fogo e o Meteoro pedem milhares de números por quadro em fitas longas: aqui basta um gerador rápido. A semente vem
// do hardware, no setup(). O login NÃO usa isto: ele continua com esp_fill_random().
static uint32_t rndState = 2463534242UL;                // nunca pode ser zero
static inline uint32_t rnd32() {
  rndState ^= rndState << 13;
  rndState ^= rndState >> 17;
  rndState ^= rndState << 5;
  return rndState;
}
static inline int   rndN(int n) { return (int)(((uint64_t)rnd32() * (uint32_t)n) >> 32); }   // 0 a n-1
static inline float frand()     { return rndN(10000) / 10000.0f; }

// Acumulador de cores (soma luz de várias partículas e distribui entre 2 LEDs vizinhos)
static float acc[MAX_LEDS][3];
static void accClear() { memset(acc, 0, (size_t)numLeds * sizeof(acc[0])); }
static void accAdd(float pos, float r, float g, float b, float a) {
  if (!(pos > -1.0f && pos < numLeds)) return;           // também descarta NaN
  int   i0 = (int)floorf(pos);
  float f  = pos - i0;
  if (i0 >= 0)            { float w = (1.0f - f) * a; acc[i0][0] += r * w; acc[i0][1] += g * w; acc[i0][2] += b * w; }
  if (i0 + 1 < numLeds)   { float w = f * a;          acc[i0+1][0] += r * w; acc[i0+1][1] += g * w; acc[i0+1][2] += b * w; }
}
static void accFlush() {
  for (int i = 0; i < numLeds; i++) putPx(i, clamp8(acc[i][0]), clamp8(acc[i][1]), clamp8(acc[i][2]));
}

// ---- Estado dos efeitos (zerado ao trocar de efeito ou de quantidade de LEDs, ver resetEffects) ----
static uint8_t heat[MAX_LEDS];                 // fogo
static uint8_t met[MAX_LEDS];                  // meteoro
static int     metPos = 0;
static float   sc[MAX_LEDS];                   // scanner (rastro)
static float   scPrev = 0;
struct Spark { float pos, vel, life; uint8_t r, g, b; bool on; };
static Spark   sparks[MAX_SPARKS];             // fogos de artifício
static bool    rkOn = false;
static float   rkPos = 0, rkVel = 0, rkWait = 0.3f, flashPos = 0, flashAmt = 0;
static float   sunT = 0;                       // nascer do sol (0..1)
static float   polPos = 0;                     // giroflex: posição dentro do ciclo
static float   gfHue = 0;                      // VU por frequência
struct Pulse { float r, amp; uint16_t hue; bool on; };
static Pulse   pulses[MAX_PULSES];             // ondas na batida
static uint16_t pulseHue = 0;
static uint8_t beatStr = 0;                    // preenchidos pelo handler do WebSocket
static bool    beatNew = false;

static void resetEffects() {
  phase = twAcc = twAccS = 0;                  // todo efeito parte do início (senão o Scanner riscaria a fita até onde a fase parou)
  ditherInit();                                // e a cor fixa não herda o arredondamento que o efeito anterior deixou em cada LED
  memset(heat, 0, sizeof(heat));  memset(met, 0, sizeof(met));   metPos = 0;
  memset(sc, 0, sizeof(sc));      scPrev = 0;
  memset(tw, 0, sizeof(tw));
  memset(sparks, 0, sizeof(sparks));
  rkOn = false; rkWait = 0.3f; flashAmt = 0;
  sunT = 0; gfHue = 0; polPos = 0;
  memset(pulses, 0, sizeof(pulses));
  beatNew = false;
}

// ---- Quantidade de LEDs ----
// O envio de cada LED leva ~30 µs: uma fita longa precisa de quadros mais espaçados (senão a CPU não respira).
static void ledsRecalc() {
  gLenScale = numLeds / 32.0f;
  uint32_t minUs  = (uint32_t)numLeds * 40UL + 3000UL;
  uint32_t baseUs = (uint32_t)FRAME_MS * 1000UL;
  gFrameUs = minUs > baseUs ? minUs : baseUs;
}
// ---- Memória disponível para a fita ----
static int ledsReducedFrom = 0;                  // > 0: no boot a quantidade salva não coube na memória e foi reduzida (valor pedido)
// Quantos LEDs cabem na memória AGORA. São duas alocações separadas: os pixels (3 bytes por LED) e o bloco de transmissão da
// biblioteca (96 bytes por LED, contínuo). Restrições: (1) o total, depois de deixar a folga LED_HEAP_RESERVE livre; (2) o bloco
// de transmissão cabe no maior bloco contínuo livre OU cabe num bloco que a biblioteca já tem reservado e vai reaproveitar.
// extraFree: memória que será liberada/reaproveitada (a da fita atual, ao ser destruída). reusableBlock: tamanho do bloco de
// transmissão que a biblioteca já mantém reservado.
static int ledsFitMem(size_t extraFree, size_t reusableBlock) {
  size_t freeH    = (size_t)ESP.getFreeHeap() + extraFree;
  size_t largest  = ESP.getMaxAllocHeap();
  if (freeH <= (size_t)LED_HEAP_RESERVE + LED_OVERHEAD_BYTES) return 0;
  int byTotal = (int)((freeH - LED_HEAP_RESERVE - LED_OVERHEAD_BYTES) / LED_BYTES_PER_LED);
  int byBlock = largest > LED_OVERHEAD_BYTES ? (int)((largest - LED_OVERHEAD_BYTES) / LED_BYTES_PER_LED) : 0;
  int byReuse = (int)(reusableBlock / LED_RMT_BYTES_PER_LED);
  if (byReuse > byBlock) byBlock = byReuse;
  return byTotal < byBlock ? byTotal : byBlock;
}
// Maior quantidade que dá para pedir agora (é o "máximo" que a página oferece). Nunca fica abaixo da quantidade em uso.
static int ledsFeasibleMax() {
  int n = ledsFitMem((size_t)numLeds * LED_BYTES_PER_LED, (size_t)numLeds * LED_RMT_BYTES_PER_LED);   // o que a fita atual libera ao ser destruída
  if (n > MAX_LEDS) n = MAX_LEDS;
  if (n < numLeds)  n = numLeds;
  return n;
}
// Cria a fita (supõe que não existe uma) com até "wanted" LEDs, conferindo a memória livre de verdade ANTES. Devolve a quantidade
// criada, que é menor que "wanted" se faltar memória. O 1º envio (que aloca o bloco da biblioteca) é feito logo em seguida.
// "reusable" = bytes que a biblioteca ainda mantém reservados e vai reaproveitar (versões antigas não os devolvem ao destruir a fita).
static int ledsBuild(int wanted, size_t reusable = 0) {
  int n = wanted;
  int fit = ledsFitMem(reusable, reusable);
  if (n > fit) n = fit;
  if (n < 1) n = 1;
  strip = new (std::nothrow) Adafruit_NeoPixel(n, ledPin, LED_TYPE);
  if (!strip) { delay(500); ESP.restart(); }     // nem o objeto coube (não deveria acontecer, há folga): reinicia
  strip->begin();
  strip->clear();
  strip->show();
  numLeds = n;
  ledsRecalc();
  resetEffects();
  forceRender = true;
  return n;
}
// Pedido de nova quantidade de LEDs com a fita ligada. Devolve true se a fita ficou com n LEDs. Se não houver memória, recusa e
// mantém a fita como estava. Primeiro manda um quadro APAGADO com o comprimento antigo (os LEDs que ficarem de fora do novo
// comprimento não receberiam mais dados e manteriam a última cor); depois destrói e recria a fita.
static bool ledsRequest(int n) {
  if (n < 1 || n > MAX_LEDS) return false;
  if (n == numLeds) return true;
  if (n > ledsFeasibleMax()) return false;       // recusa sem tocar na fita
  int old = numLeds;
  strip->clear();
  strip->show();
  uint32_t freeBefore = ESP.getFreeHeap();
  delete strip;                                  // libera os pixels e (nas versões novas da biblioteca) o bloco de transmissão
  strip = nullptr;
  // Versões antigas da biblioteca NÃO devolvem o bloco ao destruir a fita (ele fica reservado e é reaproveitado no próximo envio).
  // Se a memória livre não subiu o equivalente ao bloco, ele ainda está reservado: conta como reaproveitável (assim diminuir nunca é recusado).
  uint32_t freeAfter = ESP.getFreeHeap();
  size_t freed    = freeAfter > freeBefore ? (size_t)(freeAfter - freeBefore) : 0;
  size_t blockOld = (size_t)old * LED_RMT_BYTES_PER_LED;
  size_t reusable = (freed >= blockOld * 3 / 4) ? 0 : blockOld;
  int got = ledsBuild(n, reusable);              // confere a memória de novo, agora com a fita antiga já liberada
  if (got != n) {                                // a memória real não deu: volta ao tamanho antigo
    delete strip;
    strip = nullptr;
    ledsBuild(old, reusable);
  }
  ledsReducedFrom = 0;
  dirty = true;
  lastChange = millis();
  return got == n;
}

// ---- Fogo (estilo "Fire2012": esfria, sobe o calor, nascem faíscas na base) ----
static void heatColor(uint8_t t, uint8_t& r, uint8_t& g, uint8_t& b) {
  uint8_t t192  = (uint16_t)t * 191 / 255;
  uint8_t ramp  = (uint8_t)((t192 & 0x3F) << 2);
  if (t192 & 0x80)      { r = 255;  g = 255;  b = ramp; }
  else if (t192 & 0x40) { r = 255;  g = ramp; b = 0;    }
  else                  { r = ramp; g = 0;    b = 0;    }
}
static void fxFire(int steps) {                  // steps = passos "espaciais": o calor sobe 1 LED por passo
  steps *= 2;                                    // o fogo precisa de ~60 passos/s para parecer natural
  int cap = 8 + (int)(2.0f * gLenScale);
  if (steps > cap) steps = cap;
  int coolMax = (FIRE_COOLING * 10) / numLeds + 2;   // esfriamento por LED cai com o comprimento: a chama mantém a proporção
  int zone = (int)(7.0f * gLenScale + 0.5f);         // região onde nascem as faíscas, proporcional à fita
  if (zone < 3) zone = 3;
  if (zone > numLeds) zone = numLeds;
  for (int n = 0; n < steps; n++) {
    for (int i = 0; i < numLeds; i++) {
      int cool = rndN(coolMax);
      heat[i] = (heat[i] > cool) ? heat[i] - cool : 0;
    }
    for (int k = numLeds - 1; k >= 2; k--) heat[k] = (heat[k-1] + heat[k-2] + heat[k-2]) / 3;
    if (rndN(256) < FIRE_SPARKING) {
      int y = rndN(zone);
      int v = heat[y] + 160 + rndN(96);
      heat[y] = v > 255 ? 255 : v;
    }
  }
  for (int i = 0; i < numLeds; i++) {
    uint8_t r, g, b;
    heatColor(heat[i], r, g, b);
    putPx(i, r, g, b);
  }
}

// ---- Meteoro: ponto com cauda que se apaga de forma irregular ----
static void fxMeteor(int steps) {                // steps = passos "espaciais": o meteoro anda 1 LED por passo
  int keep = 256 - (int)((256 - 190) / gLenScale + 0.5f);   // cauda proporcional ao comprimento da fita
  if (keep < 120) keep = 120;
  if (keep > 254) keep = 254;
  int gap = 10 + (int)(10.0f * (gLenScale > 1.0f ? gLenScale : 1.0f));   // passos até a cauda sair da fita
  for (int n = 0; n < steps; n++) {
    for (int i = 0; i < numLeds; i++)
      if (rndN(10) > 3) met[i] = (uint8_t)((met[i] * keep) >> 8);
    if (metPos < numLeds) met[metPos] = 255;
    metPos++;
    if (metPos >= numLeds + gap) metPos = 0;
  }
  for (int i = 0; i < numLeds; i++) {
    float u = met[i] / 255.0f;
    u = u * u;                                   // gama
    putPx(i, (uint8_t)(st.r * u), (uint8_t)(st.g * u), (uint8_t)(st.b * u));
  }
}

// ---- Scanner (vai e vem com rastro) ----
static void fxScanner() {
  const int period = numLeds * 2;                // 2N passos: divide PHASE_WRAP sem dar salto (ver gLenScale)
  float p   = fmodf(phase * gLenScale, (float)period);
  float pos = (p < numLeds) ? p : (float)(period - 1) - p;
  float moved = fabsf(pos - scPrev);
  float decay = powf(0.72f, moved / gLenScale) * expf(-gDt * 1.0f);   // rastro proporcional ao comprimento
  for (int i = 0; i < numLeds; i++) sc[i] *= decay;
  float lo = fminf(scPrev, pos), hi = fmaxf(scPrev, pos);
  int   a  = (int)floorf(lo) - 1, bnd = (int)ceilf(hi) + 1;
  if (a < 0) a = 0;
  if (bnd > numLeds - 1) bnd = numLeds - 1;
  for (int j = a; j <= bnd; j++) {
    float dist = (j < lo) ? lo - j : ((j > hi) ? j - hi : 0.0f);
    float v = 1.0f - dist;
    if (v > sc[j]) sc[j] = v;
  }
  scPrev = pos;
  for (int i = 0; i < numLeds; i++) {
    float u = sc[i] * sc[i];
    putPx(i, (uint8_t)(st.r * u), (uint8_t)(st.g * u), (uint8_t)(st.b * u));
  }
}

// ---- Fogos de artifício 1D: foguete sobe, explode em faíscas coloridas ----
static void fireworkExplode(float pos) {
  uint32_t c = strip->ColorHSV((uint16_t)rndN(65536), 255, 255);
  uint8_t r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
  int n = (int)((14 + rndN(7)) * fmaxf(1.0f, sqrtf(gLenScale)));   // mais faíscas em fita mais longa
  if (n > MAX_SPARKS) n = MAX_SPARKS;
  for (int k = 0; k < n; k++) {
    int slot = -1;
    for (int j = 0; j < MAX_SPARKS; j++) if (!sparks[j].on) { slot = j; break; }
    if (slot < 0) break;
    float v = (3.0f + frand() * 17.0f) * gLenScale;                       // velocidade em LEDs/s acompanha o comprimento
    sparks[slot].pos  = pos;
    sparks[slot].vel  = rndN(2) ? v : -v;
    sparks[slot].life = 0.7f + frand() * 0.3f;
    sparks[slot].r = r; sparks[slot].g = g; sparks[slot].b = b;
    sparks[slot].on = true;
  }
  flashPos = pos;
  flashAmt = 1.0f;
}
static void fxFireworks() {
  const float G = 45.0f * gLenScale;             // gravidade (LEDs/s²): o foguete leva o mesmo tempo para subir em qualquer fita
  const float w = fmaxf(1.0f, gLenScale);        // espaçamento do rastro do foguete e do clarão
  float dt = simDt();
  if (!rkOn) {
    rkWait -= dt;
    if (rkWait <= 0) {
      float apex = numLeds * (0.35f + 0.55f * frand());
      if (apex < 2.0f) apex = 2.0f;
      rkVel = sqrtf(2.0f * G * apex);
      rkPos = 0; rkOn = true;
    }
  } else {
    rkVel -= G * dt;
    rkPos += rkVel * dt;
    if (rkVel <= 0 || rkPos >= numLeds - 1) {
      fireworkExplode(rkPos);
      rkOn = false;
      rkWait = 0.4f + frand() * 1.0f;
    }
  }
  for (int j = 0; j < MAX_SPARKS; j++) {
    Spark& s = sparks[j];
    if (!s.on) continue;
    s.vel *= expf(-1.2f * dt);
    s.vel -= 6.0f * gLenScale * dt;
    s.pos += s.vel * dt;
    s.life -= dt * 0.9f;
    if (s.life <= 0 || s.pos < -1.0f || s.pos > numLeds) s.on = false;
  }
  flashAmt -= dt * 6.0f;
  if (flashAmt < 0) flashAmt = 0;

  accClear();
  if (rkOn) {
    accAdd(rkPos,            255, 190, 90, 1.00f);
    accAdd(rkPos - 1.0f * w, 255, 110, 30, 0.55f);
    accAdd(rkPos - 2.0f * w, 200,  60, 10, 0.30f);
    accAdd(rkPos - 3.0f * w, 120,  30,  0, 0.15f);
  }
  for (int j = 0; j < MAX_SPARKS; j++) {
    if (!sparks[j].on) continue;
    float l = sparks[j].life * sparks[j].life;
    accAdd(sparks[j].pos, sparks[j].r, sparks[j].g, sparks[j].b, l);
  }
  if (flashAmt > 0) {
    accAdd(flashPos,         255, 255, 255, flashAmt);
    accAdd(flashPos - 1.0f * w, 255, 255, 255, flashAmt * 0.5f);
    accAdd(flashPos + 1.0f * w, 255, 255, 255, flashAmt * 0.5f);
  }
  accFlush();
}

// ---- Nascer do sol: o slider de velocidade define a duração (60 min ... 1 min) ----
static float sunDurationSec() {
  return 3600.0f * powf(1.0f / 60.0f, (st.sp - 1) / 99.0f);
}
static void fxSunrise() {
  static const float   SG[5] = {0.00f, 0.20f, 0.45f, 0.75f, 1.00f};
  static const uint8_t SR[5] = {0,  50, 255, 255, 255};
  static const uint8_t SGr[5] = {0,   0,  40, 140, 210};
  static const uint8_t SB[5] = {0,   0,   0,  20, 120};
  sunT += gDt / sunDurationSec();
  if (sunT > 1.0f) sunT = 1.0f;
  for (int i = 0; i < numLeds; i++) {
    float x = (numLeds > 1) ? (float)i / (numLeds - 1) : 0.0f;
    float g = sunT * 1.6f - x * 0.6f;
    if (g < 0) g = 0;
    if (g > 1) g = 1;
    int k = 0;
    while (k < 3 && g > SG[k + 1]) k++;
    float t = (g - SG[k]) / (SG[k + 1] - SG[k]);
    putPx(i, (uint8_t)(SR[k]  + (SR[k+1]  - SR[k])  * t),
             (uint8_t)(SGr[k] + (SGr[k+1] - SGr[k]) * t),
             (uint8_t)(SB[k]  + (SB[k+1]  - SB[k])  * t));
  }
}

// ---- Giroflex da polícia (régua): a metade do começo da fita pisca em vermelho e a do fim em azul, alternadas ----
// Cada lado dá POLICE_FLASHES piscadas rápidas, depois é a vez do outro. Ignora a cor escolhida (é sempre vermelho e azul) e
// obedece ao brilho e à velocidade. Funciona com qualquer quantidade de LEDs:
//   - 1 LED: ele alterna entre vermelho e azul;
//   - 2 ou mais: o 1º lado é o vermelho (início da fita) e o 2º é o azul (fim); com quantidade ímpar, o LED do meio
//     acompanha a cor que estiver piscando, para a fita ficar simétrica.
// Tem contador próprio (polPos), que nunca avança mais de meia piscada por quadro. Numa fita muito longa, com quadros bem
// espaçados, o ritmo fica mais lento, mas nenhuma piscada cai entre dois quadros e some.
static void fxPolice() {
  const float half  = POLICE_CYCLE / 2.0f;
  const float flash = half / POLICE_FLASHES;                    // uma piscada + a pausa depois dela
  float adv = stepRate() * gDt;
  if (adv > flash * 0.49f) adv = flash * 0.49f;
  polPos = fmodf(polPos + adv, (float)POLICE_CYCLE);
  bool red = polPos < half;                                     // de quem é a vez
  bool on  = fmodf(red ? polPos : polPos - half, flash) < flash * 0.5f;
  int  side = numLeds / 2;                                      // LEDs de cada lado (0 com 1 LED)
  int  from = red ? 0 : side;                                   // o LED do meio (quantidade ímpar) entra nos dois lados
  int  to   = red ? numLeds - side : numLeds;
  for (int i = 0; i < numLeds; i++) {
    bool lit = on && i >= from && i < to;
    putPx(i, (lit && red) ? 255 : 0, 0, (lit && !red) ? 255 : 0);
  }
}

// ---- Efeitos com música ----
static void vuRgb(float pos, uint8_t& r, uint8_t& g, uint8_t& b) {   // verde (0) -> amarelo -> vermelho (1)
  uint32_t c = strip->ColorHSV((uint16_t)((1.0f - pos) * 21845.0f), 255, 255);
  r = (c >> 16) & 255; g = (c >> 8) & 255; b = c & 255;
}

// Barra que cresce do centro para as pontas, com marcador de pico
static void drawCenterBar(float reachFrac, float peakFrac, bool fixed, uint8_t fr, uint8_t fg, uint8_t fb) {
  const float halfLeds = numLeds / 2.0f;
  const float center   = (numLeds - 1) / 2.0f;
  const float den      = fmaxf(halfLeds - 1.0f, 1.0f);
  float reach = reachFrac * halfLeds;
  int   pk    = (int)(peakFrac * halfLeds);
  if (pk >= (int)halfLeds) pk = (int)halfLeds - 1;
  for (int i = 0; i < numLeds; i++) {
    float dd = fabsf(i - center) - 0.5f;
    if (dd < 0) dd = 0;
    uint8_t r, g, b;
    if (fixed) { r = fr; g = fg; b = fb; } else vuRgb(dd / den, r, g, b);
    float k = reach - dd;
    k = (k >= 1.0f) ? 1.0f : (k <= 0.0f ? 0.0f : k * k);
    putPx(i, (uint8_t)(r * k), (uint8_t)(g * k), (uint8_t)(b * k));
    if (peakFrac > 0.03f && pk > (int)reach && (int)(dd + 0.5f) == pk) {
      if (fixed) putPx(i, 255, 255, 255); else putPx(i, r, g, b);
    }
  }
}
static void fxVuCenter() { drawCenterBar(lvl / 255.0f, peak / 255.0f, false, 0, 0, 0); }

// VU do centro cuja cor segue a frequência dominante (graves = vermelho ... agudos = roxo)
static void fxGravfreq() {
  int bi = 0; float bm = 0;
  for (int b = 0; b < NUM_BANDS; b++) if (bandSm[b] > bm) { bm = bandSm[b]; bi = b; }
  if (lvl > 25.0f) {
    float target = bi * 3400.0f;
    gfHue += (target - gfHue) * (1.0f - expf(-gDt * 12.0f));
  }
  uint32_t c = strip->ColorHSV((uint16_t)gfHue, 255, 255);
  drawCenterBar(lvl / 255.0f, peak / 255.0f, true, (c >> 16) & 255, (c >> 8) & 255, c & 255);
}

// A cada batida nasce uma onda no centro que corre até as pontas, mudando de cor
static void fxBeatRipples() {
  const float half = (numLeds - 1) / 2.0f;
  const float w    = fmaxf(1.0f, gLenScale);     // largura da onda cresce com a fita
  float dt = simDt();
  if (beatNew) {
    beatNew = false;
    int slot = -1;
    for (int j = 0; j < MAX_PULSES; j++) if (!pulses[j].on) { slot = j; break; }
    if (slot < 0) slot = 0;
    pulses[slot].r   = 0;
    pulses[slot].amp = 0.55f + 0.45f * (beatStr / 255.0f);
    pulses[slot].hue = pulseHue;
    pulses[slot].on  = true;
    pulseHue += 9000;
  }
  accClear();
  for (int j = 0; j < MAX_PULSES; j++) {
    Pulse& p = pulses[j];
    if (!p.on) continue;
    p.r += 18.0f * gLenScale * dt;               // a onda leva o mesmo tempo para chegar às pontas em qualquer fita
    float fade = 1.0f - p.r / (half + 4.0f * w);
    if (fade <= 0.02f) { p.on = false; continue; }
    float a = p.amp * fade;
    uint32_t c = strip->ColorHSV(p.hue, 255, 255);
    float R = (c >> 16) & 255, G = (c >> 8) & 255, B = c & 255;
    // Perfil contínuo: frente nítida (1 LED) e cauda que cai suavemente. A largura acompanha o comprimento da fita,
    // então a onda continua uma faixa contínua mesmo quando anda vários LEDs por quadro (fita longa).
    // Calcula só a metade direita e espelha para a esquerda.
    const float span = 3.0f * 1.5f * w;
    int iA = (int)ceilf(half + p.r - span), iB = (int)floorf(half + p.r + 1.0f);
    int c0 = (int)ceilf(half);
    if (iA < c0) iA = c0;
    if (iB > numLeds - 1) iB = numLeds - 1;
    for (int i = iA; i <= iB; i++) {
      float delta = p.r - (i - half);            // > 0: atrás da frente da onda
      float k;
      if (delta < -1.0f) continue;
      else if (delta < 0.0f) k = 1.0f + delta;
      else { float u = 1.0f - delta / span; if (u <= 0.0f) continue; k = u * u; }
      float f = a * k;
      acc[i][0] += R * f; acc[i][1] += G * f; acc[i][2] += B * f;
      int mi = numLeds - 1 - i;
      if (mi != i) { acc[mi][0] += R * f; acc[mi][1] += G * f; acc[mi][2] += B * f; }
    }
  }
  float glow = (lvl / 255.0f) * (lvl / 255.0f) * 0.25f;     // brilho suave no centro, para nunca ficar "morto"
  uint32_t gc = strip->ColorHSV((uint16_t)(pulseHue - 9000), 255, 255);
  accAdd(half, (gc >> 16) & 255, (gc >> 8) & 255, gc & 255, glow * 2.0f);
  accFlush();
}

// Cor da fita inteira = mistura de graves (vermelho), médios (verde) e agudos (azul)
static void fxSoundColor() {
  float r = 0, g = 0, b = 0;
  for (int k = 0;  k <= 3;  k++) r += bandSm[k];
  for (int k = 5;  k <= 9;  k++) g += bandSm[k];
  for (int k = 11; k <= 15; k++) b += bandSm[k];
  r /= 4.0f * 255.0f;  g /= 5.0f * 255.0f;  b /= 5.0f * 255.0f;
  float m = fmaxf(r, fmaxf(g, b));
  uint8_t R = 0, G = 0, B = 0;
  if (m > 0.03f) {
    float rn = r / m, gn = g / m, bn = b / m;
    rn *= rn; gn *= gn; bn *= bn;                // realça a faixa dominante
    float v = m * m;                             // gama
    R = (uint8_t)(255.0f * rn * v); G = (uint8_t)(255.0f * gn * v); B = (uint8_t)(255.0f * bn * v);
  }
  for (int i = 0; i < numLeds; i++) putPx(i, R, G, B);
}
// ===== FX_MODULE_END =====

void renderEffect(int whole, int wholeS) {     // whole = passos de tempo; wholeS = passos "espaciais" (escalados pelo comprimento)
  gScale16 = briScale16();
  auto put = [&](int i, uint8_t r, uint8_t g, uint8_t b) { putPx(i, r, g, b); };

  switch (st.mode) {
    case 0: {  // Cor sólida
      for (int i = 0; i < numLeds; i++) put(i, st.r, st.g, st.b);
      break;
    }
    case 1: {  // Arco-íris (as cores se distribuem por todo o comprimento; RAINBOW_REVERSE escolhe o movimento e RAINBOW_REVERSE_COLORS a ordem das cores)
      uint16_t base = (uint16_t)((uint32_t)(phase * 512.0f));
#if RAINBOW_REVERSE
      base = (uint16_t)(-(int32_t)base);               // tempo com o sinal trocado: as cores andam para o FIM da fita
#endif
      for (int i = 0; i < numLeds; i++) {
        uint16_t hue = base + (uint16_t)((uint32_t)i * 65536UL / numLeds);
#if RAINBOW_REVERSE_COLORS
        hue = (uint16_t)(-(int32_t)hue);               // ordem das cores invertida; o sentido do movimento continua o de RAINBOW_REVERSE
#endif
        uint32_t c = strip->ColorHSV(hue, 255, 255);
        put(i, (c >> 16) & 255, (c >> 8) & 255, c & 255);
      }
      break;
    }
    case 2: {  // Respirar
      float t = fmodf(phase, 100.0f);
      float v = (t < 50.0f ? t : 100.0f - t) * 2.0f;   // 0..100..0
      float k = v / 100.0f;
      k = k * k;                                        // gama: respiração mais natural
      for (int i = 0; i < numLeds; i++)
        put(i, (uint8_t)(st.r * k), (uint8_t)(st.g * k), (uint8_t)(st.b * k));
      break;
    }
    case 3: {  // Perseguir (cometa com movimento suave; cauda e velocidade proporcionais ao comprimento)
      float tail = numLeds / 4.0f;
      if (tail < 3.0f) tail = 3.0f;
      if (tail > 40.0f) tail = 40.0f;
      float head = fmodf(phase * gLenScale, (float)numLeds);
      for (int i = 0; i < numLeds; i++) {
        float d = head - i;
        if (d < 0) d += numLeds;
        if (d < tail) {
          float k = 1.0f - d / tail;
          k = k * k;                                  // cauda com queda natural
          put(i, (uint8_t)(st.r * k), (uint8_t)(st.g * k), (uint8_t)(st.b * k));
        } else {
          put(i, 0, 0, 0);
        }
      }
      break;
    }
    case 4: {  // Cintilar (a quantidade de pontos acesos acompanha o comprimento)
      for (int n = 0; n < whole; n++) {
        for (int i = 0; i < numLeds; i++) tw[i] = (tw[i] * 215) >> 8;
        int spawns = numLeds / 71;                                    // 0,45 faíscas por passo a cada 32 LEDs
        if (rndN(100) < (numLeds % 71) * 100 / 71) spawns++;
        for (int k = 0; k < spawns; k++) tw[rndN(numLeds)] = 255;
      }
      for (int i = 0; i < numLeds; i++) {
        float u = tw[i] / 255.0f;
        u = u * u;                                      // gama: o brilho some de forma suave
        put(i, (uint8_t)(st.r * u), (uint8_t)(st.g * u), (uint8_t)(st.b * u));
      }
      break;
    }
    case 5: {  // Varredura (preenche e apaga; leva o mesmo tempo em qualquer comprimento)
      int pos = (int)(phase * gLenScale) % (numLeds * 2);
      for (int i = 0; i < numLeds; i++) {
        bool lit;
        if (pos < numLeds) lit = (i <= pos);
        else               lit = (i > pos - numLeds);
        if (lit) put(i, st.r, st.g, st.b);
        else     put(i, 0, 0, 0);
      }
      break;
    }
    case 6:  fxFire(wholeS);     break;   // Fogo
    case 7:  fxMeteor(wholeS);   break;   // Meteoro
    case 8:  fxScanner();        break;   // Scanner
    case 9:  fxFireworks();      break;   // Fogos de artifício
    case 10: fxSunrise();        break;   // Nascer do sol
    case 11: fxPolice();         break;   // Giroflex da polícia
    case 12: {  // VU (barra) verde -> amarelo -> vermelho, com marcador de pico
      const float vuDen = numLeds > 1 ? (float)(numLeds - 1) : 1.0f;
      auto vuColor = [&](int i) -> uint32_t {
        float pos = (float)i / vuDen;
        return strip->ColorHSV((uint16_t)((1.0f - pos) * 21845.0f), 255, 255);
      };
      float n = lvl / 255.0f * numLeds;
      int full = (int)n;
      float frac = n - full;
      for (int i = 0; i < numLeds; i++) {
        uint32_t c = vuColor(i);
        float k = (i < full) ? 1.0f : (i == full ? frac * frac : 0.0f);
        put(i, (uint8_t)(((c >> 16) & 255) * k), (uint8_t)(((c >> 8) & 255) * k), (uint8_t)((c & 255) * k));
      }
      int pk = (int)(peak / 255.0f * numLeds);
      if (pk >= numLeds) pk = numLeds - 1;
      if (peak > 8 && pk > full) {
        uint32_t c = vuColor(pk);
        put(pk, (c >> 16) & 255, (c >> 8) & 255, c & 255);
      }
      break;
    }
    case 13: {  // Espectro espelhado (graves no centro, agudos nas pontas)
      const float half = (numLeds - 1) / 2.0f;
      for (int i = 0; i < numLeds; i++) {
        float d = (half > 0.0f) ? fabsf(i - half) / half : 0.0f;
        int b = (int)(d * NUM_BANDS);
        if (b >= NUM_BANDS) b = NUM_BANDS - 1;
        float v = bandSm[b] / 255.0f;
        uint32_t c = strip->ColorHSV((uint16_t)(b * 3400), 255, (uint8_t)(v * 255.0f));
        put(i, (c >> 16) & 255, (c >> 8) & 255, c & 255);
      }
      break;
    }
    case 14: {  // Pulso: brilho acompanha os graves, na cor escolhida
      float bass = (bandSm[0] + bandSm[1] + bandSm[2]) / (3.0f * 255.0f);
      float v = powf(bass, 1.6f);
      for (int i = 0; i < numLeds; i++)
        put(i, (uint8_t)(st.r * v), (uint8_t)(st.g * v), (uint8_t)(st.b * v));
      break;
    }
    case 15: fxVuCenter();       break;   // VU do centro
    case 16: fxGravfreq();       break;   // VU por frequência
    case 17: fxBeatRipples();    break;   // Ondas na batida
    case 18: fxSoundColor();     break;   // Cor pelo som
  }
  strip->show();
}

// ---------------------------- Persistência ----------------------------
void loadState() {
  prefs.begin("ledctl", false);   // false: cria o espaço na 1ª execução (sem erro NOT_FOUND)
  st.on   = prefs.getBool("on", st.on);
  st.r    = prefs.getUChar("r", st.r);
  st.g    = prefs.getUChar("g", st.g);
  st.b    = prefs.getUChar("b", st.b);
  st.br   = prefs.getUChar("br", st.br);
  st.mode = prefs.getUChar("mode", st.mode);
  st.sp   = prefs.getUChar("sp", st.sp);
  int n   = (int)prefs.getUShort("n", DEFAULT_LEDS);          // quantidade de LEDs escolhida na página
  int pin = (int)prefs.getUChar("pin", (uint8_t)LED_PIN);     // pino de dados escolhido na página
  int fxv = (int)prefs.getUChar("fxv", 1);                    // numeração dos efeitos usada quando o efeito foi salvo
  prefs.end();
  if (n < 1 || n > MAX_LEDS) n = DEFAULT_LEDS;
  ledPin = ledPinAllowed(pin) ? pin : LED_PIN;                // valor salvo inválido: volta ao padrão do código
  numLeds = n;                                                // a fita é criada no setup() com esta quantidade
  ledsRecalc();
  if (fxv < 2 && st.mode >= 11) st.mode = 0;      // salvo por um firmware sem o Giroflex: lá o 11 em diante eram os de áudio
  if (st.mode >= FIRST_AUDIO_MODE) st.mode = 0;   // modos de áudio dependem da página aberta
  if (st.br > 100) st.br = 100;
  if (st.sp < 1) st.sp = 1;
  if (st.sp > 100) st.sp = 100;
}

void saveState() {
  prefs.begin("ledctl", false);
  prefs.putBool("on", st.on);
  prefs.putUChar("r", st.r);
  prefs.putUChar("g", st.g);
  prefs.putUChar("b", st.b);
  prefs.putUChar("br", st.br);
  prefs.putUChar("mode", st.mode);
  prefs.putUChar("fxv", FX_NUMBERING);
  prefs.putUChar("sp", st.sp);
  prefs.putUShort("n", (uint16_t)numLeds);
  prefs.putUChar("pin", (uint8_t)ledPin);
  prefs.end();
}

// ---------------------------- Comunicação ----------------------------
String stateJson() {
  String j = "{";
  j += "\"on\":"   + String(st.on ? 1 : 0) + ",";
  j += "\"r\":"    + String(st.r) + ",";
  j += "\"g\":"    + String(st.g) + ",";
  j += "\"b\":"    + String(st.b) + ",";
  j += "\"br\":"   + String(st.br) + ",";
  j += "\"mode\":" + String(st.mode) + ",";
  j += "\"n\":" + String(numLeds) + ",\"nmax\":" + String(ledsFeasibleMax()) + ",";
  if (ledsReducedFrom > 0) j += "\"nred\":" + String(ledsReducedFrom) + ",";
  j += "\"pin\":" + String(ledPin) + ",\"pins\":[";
  { bool firstPin = true; for (int p = 0; p <= 21; p++) if (ledPinAllowed(p)) { if (!firstPin) j += ","; j += String(p); firstPin = false; } }
  j += "],\"pled\":" + String((int)ONBOARD_LED_PIN) + ",";
#if DEBUG_TELEMETRY
  j += "\"sp\":"   + String(st.sp) + ",";
  j += "\"up\":"   + String((unsigned long)(millis() / 1000UL)) + ",";   // segundos desde que a placa ligou
  j += "\"rr\":"   + String((int)esp_reset_reason()) + "}";              // motivo do último reinício
#else
  j += "\"sp\":"   + String(st.sp) + "}";
#endif
  return j;
}

void applyKV(const String& k, int v) {
  if      (k == "on")   st.on   = (v != 0);
  else if (k == "r")    st.r    = constrain(v, 0, 255);
  else if (k == "g")    st.g    = constrain(v, 0, 255);
  else if (k == "b")    st.b    = constrain(v, 0, 255);
  else if (k == "br")   st.br   = constrain(v, 0, 100);
  else if (k == "sp")   st.sp   = constrain(v, 1, 100);
  else if (k == "n")    { if (v >= 1 && v <= MAX_LEDS) ledsRequest(v); }      // quantidade de LEDs (inválido ou sem memória: ignorado; use /api/leds para saber o resultado)
  else if (k == "pin")  {                                                   // pino de dados da fita: grava e REINICIA (a biblioteca liga o pino ao hardware no boot)
    if (ledPinAllowed(v) && v != ledPin) {
      ledPin = v;
      saveState();
      pinRestart   = true;
      pinRestartAt = millis() + 1000;                                       // 1 s: dá tempo de a resposta chegar à página
    }
  }
  else if (k == "mode") { if (v >= 0 && v < NUM_MODES) st.mode = v; }
}

// true se o texto é um inteiro de até 5 dígitos, com "-" opcional na frente (vazio, letras, decimais e números enormes são recusados)
static bool intText(const String& t) {
  int n = (int)t.length(), i = 0;
  if (n > 0 && t[0] == '-') i = 1;
  if (n - i < 1 || n - i > 5) return false;
  for (; i < n; i++) if (t[i] < '0' || t[i] > '9') return false;
  return true;
}

// Mensagem no formato "chave=valor&chave=valor"
void applyCommand(const String& s) {
  uint8_t prevMode = st.mode;
  bool    prevOn   = st.on;
  int start = 0;
  while (start < (int)s.length()) {
    int amp = s.indexOf('&', start);
    if (amp < 0) amp = s.length();
    String kv = s.substring(start, amp);
    int eq = kv.indexOf('=');
    if (eq > 0) {
      String key = kv.substring(0, eq), val = kv.substring(eq + 1);
      // pino e quantidade de LEDs: texto que não é número ("abc", vazio) NÃO pode virar 0 (0 é um pino válido!)
      if ((key == "pin" || key == "n") && !intText(val)) { start = amp + 1; continue; }
      applyKV(key, val.toInt());
    }
    start = amp + 1;
  }
  if (st.mode != prevMode || (!prevOn && st.on)) resetEffects();   // efeito novo começa do zero
  forceRender = true;
  dirty = true;
  lastChange = millis();
}

void broadcastToOthers(uint8_t except) {
  String j = stateJson();
  for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i++) {
    if (i != except && wsAuthed[i] && webSocket.clientIsConnected(i)) webSocket.sendTXT(i, j);
  }
}

#if BUTTON_ENABLED
// Aperto do botão físico: liga/desliga a fita, grava o estado e avisa as páginas abertas
static void buttonToggle() {
  bool wasOn = st.on;
  st.on = !st.on;
  if (!wasOn && st.on) resetEffects();        // ao ligar, o efeito recomeça do início (ex.: nascer do sol)
  forceRender = true;
  dirty = true;                               // o liga/desliga também fica salvo na memória
  lastChange = millis();
  broadcastToOthers(255);                     // 255 = ninguém é excluído: todas as páginas atualizam o botão
  DBG_PRINTLN(st.on ? "Botao: fita LIGADA" : "Botao: fita DESLIGADA");
}
#endif

void onWsEvent(uint8_t num, WStype_t type, uint8_t* payload, size_t length) {
  if (num >= WEBSOCKETS_SERVER_CLIENT_MAX) return;
  switch (type) {
    case WStype_DISCONNECTED:
      wsAuthed[num] = false;
      wsConnAt[num] = 0;
      break;

    case WStype_CONNECTED:
      wsAuthed[num] = false;            // só passa a valer depois do "auth=<token>"
      wsConnAt[num] = millis();
      if (wsConnAt[num] == 0) wsConnAt[num] = 1;    // 0 significa "sem prazo correndo"
      break;

    case WStype_TEXT: {
      String s;
      s.reserve(length);
      for (size_t i = 0; i < length; i++) s += (char)payload[i];

      if (!wsAuthed[num]) {             // a 1ª mensagem precisa ser o token da sessão
        if (s.startsWith("auth=") && sessionValid(s.c_str() + 5)) {
          wsAuthed[num] = true;
          wsConnAt[num] = 0;
          String j = stateJson();
          webSocket.sendTXT(num, j);
        } else {
          webSocket.sendTXT(num, "{\"err\":\"auth\"}");
          webSocket.disconnect(num);
        }
        break;
      }
      if (s.startsWith("auth=")) break;
      applyCommand(s);
      broadcastToOthers(num);           // mantém outros aparelhos abertos sincronizados
      break;
    }

    case WStype_BIN: {
      // 1 byte de nível geral + 16 bytes de bandas (só de quem já fez login)
      if (wsAuthed[num] && length >= (size_t)(1 + NUM_BANDS)) {
        audioT = payload[0];
        memcpy(bandsT, payload + 1, NUM_BANDS);
        lastAudioMs = millis();
        // 18º byte (opcional): força da batida detectada pela página (0 = sem batida)
        if (length >= (size_t)(2 + NUM_BANDS) && payload[1 + NUM_BANDS] && st.mode == MODE_BEAT_RIPPLES) {
          beatStr = payload[1 + NUM_BANDS];
          beatNew = true;
        }
      }
      break;
    }

    default:
      break;
  }
}

// Derruba as conexões que não mandaram o token a tempo. Chamar a cada volta do loop().
static void wsAuthTick() {
  for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i++) {
    if (wsConnAt[i] && (int32_t)(millis() - wsConnAt[i]) > (int32_t)WS_AUTH_TIMEOUT_MS) {
      wsConnAt[i] = 0;
      webSocket.disconnect(i);
    }
  }
}

// ---------------------------- Servidor HTTP (página + API de login) ----------------------------
// A página (HTML) é pública: ela precisa carregar para mostrar a tela de login. Também são públicos o desafio de login,
// o login e o logout (que só encerra a sessão do token enviado, se houver). Todo o resto exige o cabeçalho "X-Auth: <token da sessão>".
static void sendJson(int code, const String& body) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", body);
}

static bool httpAuthed() {
  String t = server.header("X-Auth");
  return t.length() == 32 && sessionValid(t.c_str());
}

// A página tem dezenas de KB. O navegador pode guardá-la, mas precisa perguntar a cada abertura ("no-cache") se a cópia ainda vale:
// se a etiqueta (ETag, um resumo do conteúdo) for a mesma, a placa responde só "304" e não envia tudo de novo. Quando a página muda
// (firmware novo), a etiqueta muda junto, então uma página antiga nunca é mostrada.
static char pageTag[19];                          // 16 dígitos em hexadecimal, entre aspas
static void pageTagInit() {
  uint8_t h[32];
  sha256((const uint8_t*)INDEX_HTML, strlen(INDEX_HTML), h);
  pageTag[0] = '"';
  toHex(h, 8, pageTag + 1);
  pageTag[17] = '"';
  pageTag[18] = 0;
}
void handleRoot() {
  server.sendHeader("Cache-Control", "no-cache");
  server.sendHeader("ETag", pageTag);
  if (server.header("If-None-Match") == pageTag) { server.send(304); return; }
  server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
}

void handleState() {
  if (!httpAuthed()) { sendJson(401, "{\"err\":\"auth\"}"); return; }
  sendJson(200, stateJson());
}

#if DEBUG_TELEMETRY
// Recursos da placa (memória, programa, CPU) para o cartão "Recursos da placa" da página
void handleInfo() {
  if (!httpAuthed()) { sendJson(401, "{\"err\":\"auth\"}"); return; }
  String j = "{";
  j += "\"heap\":"        + String((unsigned long)ESP.getFreeHeap())        + ",";
  j += "\"heapMin\":"     + String((unsigned long)ESP.getMinFreeHeap())     + ",";
  j += "\"heapSize\":"    + String((unsigned long)ESP.getHeapSize())        + ",";
  j += "\"heapMax\":"     + String((unsigned long)ESP.getMaxAllocHeap())    + ",";
  j += "\"flash\":"       + String((unsigned long)ESP.getFlashChipSize())   + ",";
  j += "\"sketch\":"      + String((unsigned long)ESP.getSketchSize())      + ",";
  j += "\"sketchSpace\":" + String((unsigned long)ESP.getFreeSketchSpace()) + ",";
  j += "\"cpu\":"         + String((unsigned long)ESP.getCpuFreqMHz())      + ",";
  j += "\"frameUs\":"     + String((unsigned long)frameCostUs)              + ",";
  j += "\"frameMs\":"     + String((unsigned long)FRAME_MS)                 + ",";
  float tc = temperatureRead();                                              // sensor interno do chip (aproximado)
  if (isnan(tc)) tc = 0;
  j += "\"temp\":"        + String(tc, 1)                                   + ",";
  j += "\"rssi\":"        + String(WiFi.status() == WL_CONNECTED ? (int)WiFi.RSSI() : 0) + ",";
  j += "\"txp\":"         + String((int)WiFi.getTxPower())                  + ",";   // em quartos de dBm
  j += "\"lowLat\":"      + String((int)WIFI_LOW_LATENCY)                   + "}";
  sendJson(200, j);
}

#endif

// ----- API do Wi-Fi (todas exigem a sessão aberta; "connect" exige também a senha, por causa do pacote cifrado) -----
void handleWifiStatus() {
  if (!httpAuthed()) { sendJson(401, "{\"err\":\"auth\"}"); return; }
  sendJson(200, wifiStatusJson());
}
void handleWifiScanStart() {
  if (!httpAuthed()) { sendJson(401, "{\"err\":\"auth\"}"); return; }
  if (!wifiScanStart()) { sendJson(409, "{\"err\":\"busy\"}"); return; }
  sendJson(202, "{\"state\":\"running\"}");
}
void handleWifiScanGet() {
  if (!httpAuthed()) { sendJson(401, "{\"err\":\"auth\"}"); return; }
  if (wfScanState == 2)      sendJson(200, wfScanJson);
  else if (wfScanState == 1) sendJson(200, "{\"state\":\"running\"}");
  else                       sendJson(200, "{\"state\":\"idle\"}");
}
void handleWifiConnect() {
  if (!httpAuthed()) { sendJson(401, "{\"err\":\"auth\"}"); return; }
  char ssid[33], pass[65];
  int sl = 0, pl = 0;
  uint32_t wait = 0;
  int rc = authWifiDecode(server.arg("n").c_str(), server.arg("c").c_str(), server.arg("t").c_str(), ssid, sl, pass, pl, wait);
  if (rc == AUTH_OK) {
    if (!wifiStartConnect(String(ssid), String(pass))) { sendJson(409, "{\"err\":\"busy\"}"); return; }
    DBG_PRINTLN("Wi-Fi: conectando a uma rede nova...");
    sendJson(202, "{\"ok\":1}");
  } else if (rc == AUTH_LOCKED)    sendJson(429, "{\"ok\":0,\"wait\":" + String(wait) + "}");
  else if (rc == AUTH_BAD_NONCE)   sendJson(400, "{\"ok\":0,\"err\":\"nonce\"}");
  else if (rc == AUTH_BAD_CREDS)   sendJson(401, "{\"ok\":0}");
  else                             sendJson(400, "{\"ok\":0,\"err\":\"params\"}");
}
void handleWifiForget() {
  if (!httpAuthed()) { sendJson(401, "{\"err\":\"auth\"}"); return; }
  wifiForget();
  sendJson(200, "{\"ok\":1}");
}

void handleWifiPower() {
  if (!httpAuthed()) { sendJson(401, "{\"err\":\"auth\"}"); return; }
  int q = (int)server.arg("q").toInt();
  if (!wpTrialStart(q)) { sendJson(400, "{\"ok\":0,\"err\":\"params\"}"); return; }
  sendJson(200, "{\"ok\":1,\"q\":" + String(wpQ) + ",\"sec\":" + String((int)(WP_TRIAL_MS / 1000UL)) + "}");
}
void handleWifiPowerKeep() {
  if (!httpAuthed()) { sendJson(401, "{\"err\":\"auth\"}"); return; }
  if (!wpConfirm()) { sendJson(409, "{\"ok\":0,\"err\":\"notrial\"}"); return; }
  sendJson(200, "{\"ok\":1}");
}

// POST /api/leds  n=<quantidade>: troca a quantidade de LEDs e RESPONDE se foi aceita (pode ser recusada por falta de memória)
void handleLeds() {
  if (!httpAuthed()) { sendJson(401, "{\"err\":\"auth\"}"); return; }
  String a = server.arg("n");
  int n = intText(a) ? (int)a.toInt() : 0;
  if (n < 1 || n > MAX_LEDS) { sendJson(400, "{\"ok\":0,\"err\":\"params\"}"); return; }
  bool ok = ledsRequest(n);
  String j = String("{\"ok\":") + (ok ? "1" : "0") + ",\"n\":" + String(numLeds) + ",\"nmax\":" + String(ledsFeasibleMax()) + (ok ? "" : ",\"err\":\"mem\"") + "}";
  sendJson(ok ? 200 : 409, j);
  if (ok) broadcastToOthers(255);                 // as outras páginas abertas atualizam a quantidade
}

void handleChallenge() {
  char n[33];
  uint32_t wait = 0;
  if (authChallenge(n, wait) != AUTH_OK) {
    sendJson(429, "{\"wait\":" + String(wait) + "}");
    return;
  }
  sendJson(200, String("{\"salt\":\"") + authSalt + "\",\"nonce\":\"" + n + "\"}");
}

void handleLogin() {
  char tok[33] = {0};
  uint32_t wait = 0;
  int rc = authLogin(server.arg("u").c_str(), server.arg("n").c_str(), server.arg("r").c_str(), tok, wait);
  if (rc == AUTH_OK)              sendJson(200, String("{\"ok\":1,\"t\":\"") + tok + "\"}");
  else if (rc == AUTH_LOCKED)     sendJson(429, "{\"ok\":0,\"wait\":" + String(wait) + "}");
  else if (rc == AUTH_BAD_NONCE)  sendJson(400, "{\"ok\":0,\"err\":\"nonce\"}");
  else                            sendJson(401, "{\"ok\":0,\"wait\":" + String(wait) + "}");
}

void handleLogout() {
  String t = server.header("X-Auth");
  if (t.length() == 32) sessionDestroy(t.c_str());
  sendJson(200, "{\"ok\":1}");
}

void handlePasswd() {
  if (!httpAuthed()) { sendJson(401, "{\"err\":\"auth\"}"); return; }
  String tok = server.header("X-Auth");
  uint32_t wait = 0;
  int rc = authChangePassword(tok.c_str(), server.arg("n").c_str(), server.arg("r").c_str(),
                              server.arg("nu").c_str(), server.arg("ns").c_str(), server.arg("c").c_str(), wait);
  if (rc == AUTH_OK) {
    // derruba todas as conexões WebSocket; as páginas reconectam e reautenticam sozinhas
    for (uint8_t i = 0; i < WEBSOCKETS_SERVER_CLIENT_MAX; i++)
      if (webSocket.clientIsConnected(i)) webSocket.disconnect(i);
    sendJson(200, "{\"ok\":1}");
  } else if (rc == AUTH_LOCKED) {
    sendJson(429, "{\"ok\":0,\"wait\":" + String(wait) + "}");
  } else if (rc == AUTH_BAD_CREDS) {
    sendJson(401, "{\"ok\":0}");
  } else {
    sendJson(400, "{\"ok\":0}");
  }
}

// ---------------------------- Setup / Loop ----------------------------
void setup() {
#if CPU_MHZ != 160
  setCpuFrequencyMhz(CPU_MHZ);
#endif
#if DEBUG_TELEMETRY
  Serial.begin(115200);
  delay(300);
#endif

  rndState = esp_random() | 1;    // semente dos efeitos (nunca zero)
  loadState();                    // lê tudo o que foi salvo (inclusive pino e quantidade de LEDs) ANTES de ligar a fita
  ledPinsRelease();               // desconecta os pinos usados antes (a ligação sobrevive ao reinício por software)
  {                               // cria a fita com a quantidade e o pino salvos (a memória livre é conferida antes)
    int wanted = numLeds;
    ledsBuild(wanted);
    if (numLeds < wanted) ledsReducedFrom = wanted;   // não coube: a página avisa
  }
#if BUTTON_ENABLED
  buttonInit();
#endif

  authLoad();                     // carrega (ou cria) usuário e senha

  WiFi.setHostname("ledstrip");   // nome da placa enviado ao roteador via DHCP
  WiFi.persistent(false);         // não regrava a flash a cada conexão
  WiFi.setAutoReconnect(false);   // quem decide quando tentar o roteador é o linkTick(): a reconexão automática derrubaria o Wi-Fi próprio
  WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) { wfLastReason = info.wifi_sta_disconnected.reason; },
               ARDUINO_EVENT_WIFI_STA_DISCONNECTED);      // guarda o motivo da falha (veja wifiAuthReason)
  wifiLoadSaved();
  wpLoad(esp_reset_reason() == ESP_RST_BROWNOUT);   // se o último reinício foi queda de tensão, já começa com menos potência
  wifiBootSequence();             // escolhe o canal, sobe o Wi-Fi próprio e (se a rede estiver visível, ou houver redes ocultas por perto) conecta ao roteador
  DBG_PRINT("Access Point: ");
  DBG_PRINT(AP_SSID);
  DBG_PRINT("  IP: ");
  DBG_PRINTLN(WiFi.softAPIP());

  wpApply();                      // reaplica depois de conectar, por garantia
#if WIFI_LOW_LATENCY
  // Desliga a economia de energia do Wi-Fi: principal causa de atraso (100-500 ms)
  WiFi.setSleep(false);
#else
  WiFi.setSleep(true);                     // economia de energia: esquenta menos, comandos mais lentos
#endif

  // ----- Atualização pela rede (OTA) -----
  ArduinoOTA.setHostname("ledstrip");
  ArduinoOTA.setPassword(OTA_PASS);
  ArduinoOTA.onStart([]() {
    otaBusy = true;
    otaLastLit = -1;
    strip->clear();
    strip->show();
    DBG_PRINTLN("OTA: atualizando...");
  });
  ArduinoOTA.onProgress([](unsigned int done, unsigned int total) {
    int lit = (int)((uint64_t)done * numLeds / total);
    if (lit != otaLastLit) {              // barra azul de progresso na fita
      otaLastLit = lit;
      for (int i = 0; i < numLeds; i++) strip->setPixelColor(i, i < lit ? strip->Color(0, 0, 60) : 0);
      strip->show();
    }
  });
  ArduinoOTA.onEnd([]() {
    for (int i = 0; i < numLeds; i++) strip->setPixelColor(i, strip->Color(0, 60, 0));
    strip->show();
    DBG_PRINTLN("OTA: concluido, reiniciando.");
  });
  ArduinoOTA.onError([](ota_error_t err) {
    for (int i = 0; i < numLeds; i++) strip->setPixelColor(i, strip->Color(60, 0, 0));
    strip->show();
    DBG_PRINTF("OTA: erro %u\n", (unsigned)err);
    (void)err;
    delay(1500);
    otaBusy = false;
    forceRender = true;
    wasOff = false;                       // com a fita desligada, faz o loop() apagá-la de novo (senão ficaria vermelha)
  });
  ArduinoOTA.begin();                     // também inicia o mDNS (ledstrip.local)
  MDNS.addService("http", "tcp", 80);
  DBG_PRINTLN("OTA pronto. mDNS: http://ledstrip.local");

  pageTagInit();
  static const char* hdrKeys[] = {"X-Auth", "If-None-Match"};
  server.collectHeaders(hdrKeys, 2);      // o servidor só lê os cabeçalhos pedidos aqui
  server.on("/", HTTP_GET, handleRoot);
  server.on("/state", HTTP_GET, handleState);
#if DEBUG_TELEMETRY
  server.on("/api/info", HTTP_GET, handleInfo);
#endif
  server.on("/api/challenge", HTTP_GET, handleChallenge);
  server.on("/api/login", HTTP_GET, handleLogin);
  server.on("/api/logout", HTTP_POST, handleLogout);
  server.on("/api/passwd", HTTP_POST, handlePasswd);
  server.on("/api/wifi/status", HTTP_GET, handleWifiStatus);
  server.on("/api/wifi/scan", HTTP_GET, handleWifiScanGet);
  server.on("/api/wifi/scan", HTTP_POST, handleWifiScanStart);
  server.on("/api/wifi/connect", HTTP_POST, handleWifiConnect);
  server.on("/api/wifi/forget", HTTP_POST, handleWifiForget);
  server.on("/api/wifi/power", HTTP_POST, handleWifiPower);
  server.on("/api/wifi/power/keep", HTTP_POST, handleWifiPowerKeep);
  server.on("/api/leds", HTTP_POST, handleLeds);
  server.on("/favicon.ico", HTTP_GET, []() { server.send(204); });
  server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
  server.begin();

  webSocket.begin();
  webSocket.onEvent(onWsEvent);
  webSocket.enableHeartbeat(15000, 3000, 2);   // libera conexões de aparelhos que sumiram
  DBG_PRINTLN("Servidor Web + WebSocket iniciados.");
}

void loop() {
  ArduinoOTA.handle();
  if (otaBusy) { delay(1); return; }      // durante a atualização, nada mais roda

  webSocket.loop();
  wsAuthTick();
  server.handleClient();
  wifiTick();
  wpTick();
  if (pinRestart && (int32_t)(millis() - pinRestartAt) >= 0) {   // pino trocado: apaga a fita (no pino antigo), grava e reinicia
    pinRestart = false;                                         // dispara uma única vez
    strip->clear();
    strip->show();
    ledPinsRelease();                                           // solta o pino antigo (ledPin já é o novo)
    saveState();
    delay(100);
    ESP.restart();
  }
#if BUTTON_ENABLED
  if (buttonPressedEvent()) buttonToggle();
#endif

  unsigned long nowUs = micros();
  static unsigned long lastShowUs = 0;      // último envio à fita feito aqui (veja IDLE_REFRESH_MS)

  if (!st.on) {
    if (!wasOff) {
      strip->clear();
      strip->show();
      wasOff = true;
      lastShowUs = nowUs;
    }
    lastFrameUs = nowUs;
  } else {
    wasOff = false;
    bool animated  = (st.mode != 0);
    bool dithering = (!animated && briScale16() < DITHER_BELOW);   // cor fixa em brilho baixo: alterna níveis a cada quadro
    if (forceRender || ((animated || dithering) && (nowUs - lastFrameUs) >= (unsigned long)gFrameUs)) {
      float dt = (nowUs - lastFrameUs) / 1000000.0f;
      if (dt > 0.1f) dt = 0.1f;
      lastFrameUs = nowUs;
      gDt = dt;
      if (st.mode >= FIRST_AUDIO_MODE) updateAudio(dt);

      int whole = 0, wholeS = 0;
      if (animated) {
        float adv = stepRate() * dt;
        phase += adv;
        if (phase >= PHASE_WRAP) phase -= PHASE_WRAP;
        twAcc += adv;
        whole = (int)twAcc;
        twAcc -= whole;
        int capT = 4 + (int)(gFrameUs / 10000UL);                 // quadros mais espaçados (fita longa) precisam de mais passos por quadro
        if (whole > capT) whole = capT;
        twAccS += adv * gLenScale;                                 // passos "espaciais": acompanham o comprimento da fita
        wholeS = (int)twAccS;
        twAccS -= wholeS;
        int capS = capT + (int)(2.0f * gLenScale);
        int need = (int)(capT * gLenScale) + 1;                    // o bastante para a velocidade máxima na fita longa...
        int most = 60000 / numLeds;                                // ...desde que o quadro não fique pesado demais para a CPU
        if (need > most) need = most;
        if (capS < need) capS = need;
        if (wholeS > capS) wholeS = capS;
      }
      forceRender = false;
#if DEBUG_TELEMETRY
      uint32_t t0 = micros();
#endif
      renderEffect(whole, wholeS);
      lastShowUs = nowUs;
#if DEBUG_TELEMETRY
      frameCostUs += ((float)(micros() - t0) - frameCostUs) * 0.1f;   // média móvel do custo do quadro
#endif
    }
  }

#if IDLE_REFRESH_MS > 0
  // Fita parada: reenvia o último quadro como está. É só show(), sem redesenhar: refazer a conta do dithering poderia fazer a cor
  // oscilar um nível a cada reenvio.
  if (nowUs - lastShowUs >= IDLE_REFRESH_MS * 1000UL) {
    strip->show();
    lastShowUs = nowUs;
  }
#else
  (void)lastShowUs;
#endif

  // Salva na memória flash 0,6 s após a última alteração (sem desgastar: só grava quando você solta o slider)
  if (dirty && millis() - lastChange > 600) {
    saveState();
    dirty = false;
  }

  linkTick();   // reconexão com o roteador, sem derrubar quem está no Wi-Fi próprio

  delay(1);   // cede tempo à pilha Wi-Fi (o ESP32-C3 tem um núcleo só)
}
