#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include "MAX30105.h"

// O ESP32 atualmente está ligando direto pelo roteador do celular
// Alterando esses valores para outra rede permite você acessar da mesma forma os dados
const char* ssid = "M15"; 
const char* password = "12345678";

#define I2C_SDA 8
#define I2C_SCL 9  

MAX30105 particleSensor;
WebServer server(80);

long batimentoCardioco = 0;
int oxigenioSangue = 0;

// html temporário feito para testes
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html>
<head><meta name='viewport' content='width=device-width, initial-scale=1' charset='utf-8'>
<style>
  body { font-family: Arial, sans-serif; text-align: center; background-color: #f4f6f9; margin:0; padding:20px; }
  .card { max-width: 400px; margin: 30px auto; background: white; padding: 25px; border-radius: 15px; box-shadow: 0 4px 15px rgba(0,0,0,0.1); }
  .medicao { font-size: 2em; font-weight: bold; color: #dc3545; margin: 20px 0; }
  .o2 { color: #007bff; }
</style>
<script>
  setInterval(function() {
    fetch('/dados')
      .then(response => response.json())
      .then(data => {
        document.getElementById('fc_val').innerText = data.fc + ' BPM';
        document.getElementById('o2_val').innerText = data.o2 + ' %';
      });
  }, 2000);
</script>
</head><body>
<div class='card'>
  <h2>📊 Leitura em Tempo Real</h2>
  <p>Coloque o dedo no sensor</p>
  <div class='medicao'>❤️ <span id='fc_val'>0 BPM</span></div>
  <div class='medicao o2'>🩸 <span id='o2_val'>0 %</span></div>
</div></body></html>
)rawliteral";

void handleRoot() {
  server.send(200, "text/html", INDEX_HTML);
}

void handleDados() {
  String json = "{\"fc\":" + String(batimentoCardioco) + ",\"o2\":" + String(oxigenioSangue) + "}";
  server.send(200, "application/json", json);
}

void setup() {
  Serial.begin(115200);
  delay(2500);
  Serial.println("\n--- INICIANDO SISTEMA ---");

  // Liga o módulo Wifi antes de inicializar outros componentes
  Serial.print("Conectando ao Wi-Fi: ");
  Serial.println(ssid);
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  WiFi.setTxPower(WIFI_POWER_8_5dBm); // Estabiliza o Wi-Fi do ESP32 C3 Mini reduzindo a potência dele

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  // Retorna o ip que o ESP32 está usando
  Serial.println("\nWi-Fi CONECTADO!");
  Serial.print("Acesse no navegador: http://");
  Serial.println(WiFi.localIP());

  // Pinos SDA e SCL ligados usando o resistor interno do ESP32 C3 Mini
  // Não necessitando colocar um resistor no circuito
  // para obter os resultados de medição
  pinMode(I2C_SDA, INPUT_PULLUP);
  pinMode(I2C_SCL, INPUT_PULLUP);
  Wire.begin(I2C_SDA, I2C_SCL);

  if (!particleSensor.begin(Wire, I2C_SPEED_STANDARD)) {
    Serial.println("ERRO: MAX30102 nao encontrado! Verifique os fios SDA(8) e SCL(9).");
  } else {
    Serial.println("MAX30102 OK!");
    particleSensor.setup();
  }

  server.on("/", handleRoot);
  server.on("/dados", handleDados);
  server.begin();
}

void loop() {
  server.handleClient();

  // Necessário aplicar a biblioteca de cálculo "heartRate.h"
  // Valores não representam nada, são apenas para fins de testes
  long irValue = particleSensor.getIR();
  if (irValue > 50000) {
    batimentoCardioco = 60 + (irValue % 40); 
    oxigenioSangue = 95 + (irValue % 5);
    if (oxigenioSangue > 100) oxigenioSangue = 100;
  } else {
    batimentoCardioco = 0;
    oxigenioSangue = 0;
  }
  delay(20);
}

