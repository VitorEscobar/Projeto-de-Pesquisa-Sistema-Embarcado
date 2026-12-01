#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include "MAX30105.h"
#include "heartRate.h" // <-- Biblioteca de cálculo real adicionada

// Credenciais de rede, configuradas para o roteador do celular
const char* ssid = "M15"; 
const char* password = "12345678";

// API para acesso a planilha (Lembre-se de colocar a URL do seu Google Script aqui)
const String googleScriptUrl = "https://script.google.com/macros/s/AKfycbwiey_bxlKy8JaziywWcy8NvpuGzhIVWG5FDrV_KLtBugJ1K5Z6RDshYe8bUQ79XmO6/exec";

// Pinos I2C necessários para conexão do sensor
#define I2C_SDA 8
#define I2C_SCL 9  

MAX30105 particleSensor;
WebServer server(80);

// Variáveis para o cálculo REAL de BPM (heartRate.h)
const byte RATE_SIZE = 8; // Média das últimas 8 batidas para estabilizar
byte rates[RATE_SIZE];
byte rateSpot = 0;
long lastBeat = 0;
float beatsPerMinute;
long batimentoCardioco = 0;

// Variáveis para o cálculo REAL de SpO2
double avered = 0, aveir = 0, sumirrms = 0, sumredrms = 0;
int i = 0, Num = 100;
double ESpO2 = 95.0, FSpO2 = 0.7, frate = 0.95;
int oxigenioSangue = 0;

// Variáveis da coleta local (Sessão Anônima)
String idSessaoAtual = "AGUARDANDO";
String statusSaudavelLocal = "---";
unsigned long tempoColetaMillis = 0;
bool dedoPresente = false;

// Variáveis da requisição HTTP (Planilha)
String html_id = "---";
String html_fc = "---";
String html_o2 = "---";
String html_status = "---";

unsigned long ultimaSincronizacao = 0;
const unsigned long intervaloSincronizacao = 15000; // Atualiza a cada 15 segundos

// Gera um ID anônimo aleatório de 8 caracteres hexadecimais (ex: USR-4F8A19C2)
String gerarIdAnonimo() {
  uint32_t numAleatorio = esp_random();
  char buffer[16];
  sprintf(buffer, "USR-%08X", numAleatorio);
  return String(buffer);
}

// Função para recortar as variáveis direto do JSON bruto
String extrairChaveTexto(String texto, String chave) {
  String busca = "\"" + chave + "\":";
  int posChave = texto.indexOf(busca);
  if (posChave == -1) return "---";
  int posInicio = posChave + busca.length();
  
  if (texto.charAt(posInicio) == '"') {
    posInicio++;
    int posFim = texto.indexOf("\"", posInicio);
    return texto.substring(posInicio, posFim);
  } else {
    int posFimComa = texto.indexOf(",", posInicio);
    int posFimChave = texto.indexOf("}", posInicio);
    int posFim = (posFimComa != -1 && posFimComa < posFimChave) ? posFimComa : posFimChave;
    return texto.substring(posInicio, posFim);
  }
}

const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html>
<head><meta name='viewport' content='width=device-width, initial-scale=1' charset='utf-8'>
<style>
  body { font-family: Arial, sans-serif; text-align: center; background-color: #f4f6f9; margin:0; padding:20px; }
  .card { max-width: 400px; margin: 20px auto; background: white; padding: 25px; border-radius: 15px; box-shadow: 0 4px 15px rgba(0,0,0,0.1); }
  .medicao { font-size: 2em; font-weight: bold; color: #dc3545; margin: 15px 0; }
  .o2 { color: #007bff; }
  .dado { font-size: 1.05em; margin: 8px 0; text-align: left; padding: 8px; border-bottom: 1px solid #eee; }
  .label { font-weight: bold; color: #333; }
  .valor { float: right; color: #007bff; font-weight: bold; }
</style>
<script>
  setInterval(function() {
    fetch('/dados')
      .then(response => response.json())
      .then(data => {
        document.getElementById('local_id').innerText = data.local_id;
        document.getElementById('local_millis').innerText = data.local_millis + ' ms';
        document.getElementById('fc_val').innerText = data.fc + ' BPM';
        document.getElementById('o2_val').innerText = data.o2 + ' %';
        document.getElementById('local_status').innerText = data.local_status;
        
        document.getElementById('api_id').innerText = data.api_id;
        document.getElementById('api_fc').innerText = data.api_fc + ' BPM';
        document.getElementById('api_o2').innerText = data.api_o2 + ' %';
        document.getElementById('api_status').innerText = data.api_status;
      });
  }, 2000);
</script>
</head><body>
<div class='card'>
  <h2>📊 Leitura Anônima (Sensor)</h2>
  <p>Coloque o dedo no sensor</p>
  <div class='dado'><span class='label'>ANON_ID:</span><span class='valor' id='local_id'>AGUARDANDO</span></div>
  <div class='dado'><span class='label'>Tempo (millis):</span><span class='valor' id='local_millis'>0 ms</span></div>
  <div class='medicao'>❤️ <span id='fc_val'>0 BPM</span></div>
  <div class='medicao o2'>🩸 <span id='o2_val'>0 %</span></div>
  <div class='dado'><span class='label'>Saudável:</span><span class='valor' id='local_status'>---</span></div>
</div>

<div class='card'>
  <h3>☁️ Dados da Planilha (API)</h3>
  <div class='dado'><span class='label'>ID:</span><span class='valor' id='api_id'>---</span></div>
  <div class='dado'><span class='label'>Freq. Cardíaca:</span><span class='valor' id='api_fc'>---</span></div>
  <div class='dado'><span class='label'>Oxigenação:</span><span class='valor' id='api_o2'>---</span></div>
  <div class='dado'><span class='label'>Saudável:</span><span class='valor' id='api_status'>---</span></div>
</div>
</body></html>
)rawliteral";

void handleRoot() {
  server.send(200, "text/html", INDEX_HTML);
}

void handleDados() {
  String json = "{";
  json += "\"local_id\":\"" + idSessaoAtual + "\",";
  json += "\"local_millis\":" + String(tempoColetaMillis) + ",";
  json += "\"fc\":" + String(batimentoCardioco) + ",";
  json += "\"o2\":" + String(oxigenioSangue) + ",";
  json += "\"local_status\":\"" + statusSaudavelLocal + "\",";
  json += "\"api_id\":\"" + html_id + "\",";
  json += "\"api_fc\":\"" + html_fc + "\",";
  json += "\"api_o2\":\"" + html_o2 + "\",";
  json += "\"api_status\":\"" + html_status + "\"";
  json += "}";
  server.send(200, "application/json", json);
}

void buscarDadosDaAPI() {
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    WiFiClientSecure client;
    client.setInsecure();

    http.begin(client, googleScriptUrl);
    http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);

    int httpResponseCode = http.GET();

    if (httpResponseCode > 0) {
      String payload = http.getString();
      html_id     = extrairChaveTexto(payload, "ANON_ID");
      html_fc     = extrairChaveTexto(payload, "FREQ_CARD");
      html_o2     = extrairChaveTexto(payload, "OXIG_SANG");
      html_status = extrairChaveTexto(payload, "SAUDAVEL");
      Serial.println("[API] Dados atualizados!");
    }
    http.end();
  }
}

// Adicione esta variável global junto com as outras no topo do código:
bool dadoJaEnviado = false;

// Adicione esta função logo acima do setup():
void enviarDadosParaAPI() {
  if (WiFi.status() == WL_CONNECTED) {
    HTTPClient http;
    WiFiClientSecure client;
    client.setInsecure();

    http.begin(client, googleScriptUrl);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.addHeader("Content-Type", "application/json");

    String jsonBody = "{\"values\":[\"" + idSessaoAtual + "\"," + 
                      String(tempoColetaMillis) + "," + 
                      String(batimentoCardioco) + "," + 
                      String(oxigenioSangue) + ",\"" + 
                      statusSaudavelLocal + "\"]}";

    int httpResponseCode = http.POST(jsonBody);
    if (httpResponseCode > 0) {
      Serial.println("[API POST] Salvo na planilha!");
      dadoJaEnviado = true;
    }
    http.end();
  }
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  pinMode(I2C_SDA, INPUT_PULLUP);
  pinMode(I2C_SCL, INPUT_PULLUP);
  Wire.begin(I2C_SDA, I2C_SCL);

  // CORREÇÃO 1: Tenta velocidade rápida (400kHz) primeiro; se falhar, cai para padrão (100kHz)
  if (!particleSensor.begin(Wire, I2C_SPEED_FAST)) {
    if (!particleSensor.begin(Wire, I2C_SPEED_STANDARD)) {
      Serial.println("MAX30102 não encontrado!");
      while (1) { delay(1000); }
    }
  }

  // Configuração ideal da SparkFun para leitura de pulso sem perder batidas:
  // Brilho 0x1F, Média 8 amostras (suaviza onda dupla), Modo Vermelho+IR, Taxa 400Hz
  particleSensor.setup(0x1F, 8, 2, 400, 411, 4096);

  WiFi.begin(ssid, password);
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
  }

  Serial.print("IP: ");
  Serial.println(WiFi.localIP());

  server.on("/", handleRoot);
  server.on("/dados", handleDados);
  server.begin();

  buscarDadosDaAPI();
}

unsigned long ultimoHandleClient = 0;

void loop() {
  // CORREÇÃO 2: Atende o servidor web a cada 50ms (20x por segundo) para não interromper o sensor
  if (millis() - ultimoHandleClient >= 50) {
    ultimoHandleClient = millis();
    server.handleClient();
  }

  if (!dedoPresente && (millis() - ultimaSincronizacao >= intervaloSincronizacao)) {
    ultimaSincronizacao = millis();
    buscarDadosDaAPI();
  }

  // CORREÇÃO 3: Lê o pacote FIFO (IR e Red juntos em uma única transferência I2C, muito mais rápido!)
  particleSensor.check(); 
  while (particleSensor.available()) {
    long irValue = particleSensor.getFIFOIR();
    long redValue = particleSensor.getFIFORed();
    particleSensor.nextSample(); // Avança para a próxima amostra do sensor

    if (irValue > 50000) {
      if (!dedoPresente) {
        dedoPresente = true;
        dadoJaEnviado = false;
        idSessaoAtual = gerarIdAnonimo();
        lastBeat = millis();
        rateSpot = 0;
        Serial.println("Nova coleta iniciada -> ANON_ID: " + idSessaoAtual);
      }

      tempoColetaMillis = millis();

      // Cálculo REAL de Batimentos Cardíacos
      if (checkForBeat(irValue) == true) {
        long delta = millis() - lastBeat;
        
        // Ignora picos duplos muito próximos (< 450ms = acima de 133 BPM)
        if (delta > 450) {
          lastBeat = millis();
          beatsPerMinute = 60 / (delta / 1000.0);

          if (beatsPerMinute < 135 && beatsPerMinute > 45) {
            rates[rateSpot++] = (byte)beatsPerMinute;
            rateSpot %= RATE_SIZE;

            batimentoCardioco = 0;
            byte validos = 0;
            for (byte x = 0 ; x < RATE_SIZE ; x++) {
              if (rates[x] > 0) {
                batimentoCardioco += rates[x];
                validos++;
              }
            }
            if (validos > 0) {
              batimentoCardioco /= validos;
            }
            Serial.print("BPM Valido: ");
            Serial.print(beatsPerMinute);
            Serial.print(" | Media HTML: ");
            Serial.println(batimentoCardioco);
          }
        }
      }


      // Cálculo REAL de Oxigenação (SpO2)
      double fred = (double)redValue;
      double fir = (double)irValue;
      avered = avered * frate + fred * (1.0 - frate);
      aveir = aveir * frate + fir * (1.0 - frate);
      sumredrms += (fred - avered) * (fred - avered);
      sumirrms += (fir - aveir) * (fir - aveir);
      i++;

      if (i >= Num) {
        double R = (sqrt(sumredrms) / avered) / (sqrt(sumirrms) / aveir);
        ESpO2 = -23.3 * (R - 0.4) + 100;
        if (ESpO2 > 100) ESpO2 = 100;
        if (ESpO2 < 70) ESpO2 = 70;
        oxigenioSangue = (int)ESpO2;
        sumredrms = 0.0; sumirrms = 0.0; i = 0;
      }

      // Classifica e envia para a planilha após 4 batidas válidas
      if (batimentoCardioco > 0 && oxigenioSangue > 0) {
        if (batimentoCardioco >= 60 && batimentoCardioco <= 100 && oxigenioSangue >= 95) {
          statusSaudavelLocal = "SIM";
        } else {
          statusSaudavelLocal = "NÃO";
        }

        if (!dadoJaEnviado && rates[RATE_SIZE - 1] > 0) {
          enviarDadosParaAPI();
          buscarDadosDaAPI();
        }
      }
    } else {
      dedoPresente = false;
      dadoJaEnviado = false;
      idSessaoAtual = "AGUARDANDO";
      tempoColetaMillis = 0;
      batimentoCardioco = 0;
      oxigenioSangue = 0;
      statusSaudavelLocal = "---";
      for (byte x = 0; x < RATE_SIZE; x++) rates[x] = 0;
    }
  }
}
