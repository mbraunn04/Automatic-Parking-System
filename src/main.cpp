// ---------------------------------------------------------------------------------- //
// PROJETO UERGS PORTAS ABERTAS - SISTEMA DE ESTACIONAMENTO AUTOMÁTICO COM ARDUINO    //
// ---------------------------------------------------------------------------------- //


// ============================== BIBLIOTECAS ============================== //

#include <Arduino.h>
#include <Servo.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ============================== OBJETOS ============================== //

Servo cancela;
LiquidCrystal_I2C lcd(0x27, 16, 2);   // endereço 0x27, 16 colunas, 2 linhas

// ============================== ESTADOS DA CANCELA ============================== //

enum EstadoCancela {
  CANCELA_FECHADA,
  CANCELA_ABRINDO,
  CANCELA_ABERTA,
  CANCELA_FECHANDO
};

// ============================== PINOS ============================== //

#define pin_sensor1_cancela A0
#define pin_sensor2_cancela A1
#define pin_cancela 13
#define TOTAL_SENSORES 3

const int pins_sensores_vagas[TOTAL_SENSORES] = {2, 3, 4};
const int pins_LEDs[TOTAL_SENSORES] = {7, 8, 9};

// ============================== VARIÁVEIS DE ESTADO ============================== //

int vagasLivres = 0;
EstadoCancela estadoCancela = CANCELA_FECHADA;
int posicaoCancela = 0;
int sts_cancela_ent = 0, sts_cancela_saida = 0;
int sts_vagas[TOTAL_SENSORES];

// ============================== TEMPORIZAÇÕES ============================== //

// Leitura das vagas
unsigned long tempoAnterior = 0;
const unsigned long INTERVALO_LEITURA = 500;

// Fechamento seguro da cancela
unsigned long inicioSensoresLivres = 0;
bool aguardandoFechamento = false;
const unsigned long TEMPO_SEGURO_FECHAMENTO = 1500;

// Movimento do servo
unsigned long ultimoPassoServo = 0;
const unsigned long INTERVALO_PASSO_SERVO = 15; // Move 1 grau a cada 15 ms
const int POSICAO_ABERTA = 90;

// Ângulos reais enviados ao servo - lógica inversa, pois o servo foi montado ao contrário
const int SERVO_ANGULO_FECHADA = 90;  // ângulo em que a cancela fica BAIXA
const int SERVO_ANGULO_ABERTA  = 0;   // ângulo em que a cancela fica LEVANTADA

// Variáveis usadas apenas para não repetir mensagens no Monitor Serial
int ultimaPosicaoRelatada = -1;
int ultimoSensorEntrada = HIGH;
int ultimoSensorSaida = HIGH;
int vagasAnterior = -1;

// ============================== VARIÁVEIS DO LCD ============================== //

char lcdConteudo[2][17];                    // Cópia do que está escrito em cada linha do LCD
char lcdAviso[17] = "";                     // aviso temporário exibido na linha 2
unsigned long inicioAviso = 0;
bool avisoAtivo = false;
const unsigned long DURACAO_AVISO = 2000;   // tempo que um aviso fica na tela (ms)

// =========================== PROTÓTIPOS DE FUNÇÕES =========================== //

void atualizarServo();
void escreverServo(int posicaoLogica);
void definirEstadoCancela(EstadoCancela novoEstado, const char* motivo);
void registrarAlteracaoSensores();
const char* nomeEstadoCancela(EstadoCancela estado);
int posicaoAlvo(EstadoCancela estado);
int controleVagas();
void lcdEscreverLinha(uint8_t linha, const char* texto);
void lcdMostrarAviso(const char* texto);
void atualizarLCD();

// ================================== SETUP ================================== //

void setup() {
  Serial.begin(9600);

  // Inicialização do LCD
  lcd.init();
  lcd.backlight();
  lcdEscreverLinha(0, "UERGS Portas");
  lcdEscreverLinha(1, "Abertas");
  delay(1500);

  // Configuração dos pinos das vagas
  for (int i = 0; i < TOTAL_SENSORES; i++) {
    pinMode(pins_sensores_vagas[i], INPUT);
    pinMode(pins_LEDs[i], OUTPUT);
  }

  // Configuração dos pinos da cancela
  pinMode(pin_sensor1_cancela, INPUT);
  pinMode(pin_sensor2_cancela, INPUT);
  
  // Guarda o estado inicial dos sensores
  ultimoSensorEntrada = digitalRead(pin_sensor1_cancela);
  ultimoSensorSaida = digitalRead(pin_sensor2_cancela);

  // Controle do servo
  cancela.attach(pin_cancela);
  escreverServo(posicaoCancela);

  // Mensagens iniciais
  Serial.println("Sistema iniciado. Cancela fechada.");
  Serial.print("Sensores iniciais - entrada: ");
  Serial.print(ultimoSensorEntrada == LOW ? "DETECTADO" : "LIVRE"); // (condição ? valor_se_verdadeiro : valor_se_falso)
  Serial.print(" | saida: ");
  Serial.println(ultimoSensorSaida == LOW ? "DETECTADO" : "LIVRE"); // (condição ? valor_se_verdadeiro : valor_se_falso)

  lcdEscreverLinha(0, "Sistema iniciado");
  lcdEscreverLinha(1, "Cancela fechada");
  delay(1000);
}

// ================================== LOOP ================================== //

void loop() {
  unsigned long tempoAtual = millis(); // Tempo (ms) desde que o Arduino ligou

  // -------------------------------------------------------------------------------
  // LEITURA PERIÓDICA DAS VAGAS (a cada 500 ms)
  // -------------------------------------------------------------------------------
  if (tempoAtual - tempoAnterior >= INTERVALO_LEITURA) {
    tempoAnterior = tempoAtual; // Marca o momento da leitura atual

    vagasLivres = controleVagas(); // Lê os sensores, atualiza os LEDs e conta as vagas

    if (vagasLivres != vagasAnterior) { // Só imprime o relatório se o número de vagas mudou
      Serial.println("====================================");
      Serial.print("TOTAL DE VAGAS LIVRES: ");
      Serial.print(vagasLivres);
      Serial.print("/");
      Serial.println(TOTAL_SENSORES);
      Serial.println("------------------------------------");

      for (int i = 0; i < TOTAL_SENSORES; i++) {
        Serial.print("Vaga ");
        Serial.print(i + 1);
        Serial.print(": ");
        Serial.println(sts_vagas[i] == 1 ? "[ LIVRE ]" : "[ OCUPADA ]"); // (condição ? valor_se_verdadeiro : valor_se_falso)
      }
      Serial.println("====================================\n");

      vagasAnterior = vagasLivres; // Guarda o valor de vagas livres atual  
    }
  }

  // -------------------------------------------------------------------------------
  // LEITURA DOS SENSORES DA CANCELA (em toda volta do loop)
  // -------------------------------------------------------------------------------
  sts_cancela_ent = digitalRead(pin_sensor1_cancela);
  sts_cancela_saida = digitalRead(pin_sensor2_cancela);

  registrarAlteracaoSensores(); // Se algum sensor mudou, avisa no Serial/LCD
 
  bool sensoresLivres = (sts_cancela_ent == HIGH && sts_cancela_saida == HIGH); // true somente quando NENHUM dos dois sensores detecta carro

  // -------------------------------------------------------------------------------
  // MÁQUINA DE ESTADOS DA CANCELA
  // -------------------------------------------------------------------------------

  // ESTADO: FECHADA
  if (estadoCancela == CANCELA_FECHADA) {
    if ((sts_cancela_ent == LOW && vagasLivres > 0) || sts_cancela_saida == LOW) {
      const char* motivo = sts_cancela_saida == LOW ? "veiculo detectado na saida" : "veiculo detectado na entrada e ha vaga"; // (condição ? valor_se_verdadeiro : valor_se_falso)
      lcdMostrarAviso(sts_cancela_saida == LOW ? "Veiculo saindo" : "Veiculo entrando");
      definirEstadoCancela(CANCELA_ABRINDO, motivo);
      aguardandoFechamento = false;
    }
  }

  // ESTADO: ABERTA
  else if (estadoCancela == CANCELA_ABERTA) {
    if (!sensoresLivres) {
      aguardandoFechamento = false; // Tem veículo sobre um dos sensores
    } else if (!aguardandoFechamento) {
      inicioSensoresLivres = millis();
      aguardandoFechamento = true;
    } else if (millis() - inicioSensoresLivres >= TEMPO_SEGURO_FECHAMENTO) {
      definirEstadoCancela(CANCELA_FECHANDO, "sensores livres pelo tempo de seguranca");
      aguardandoFechamento = false;
    }
  }

  // ESTADO: FECHANDO
  else if (estadoCancela == CANCELA_FECHANDO) {
    if (!sensoresLivres) {
      lcdMostrarAviso("Veiculo! Reabre");
      definirEstadoCancela(CANCELA_ABRINDO, "sensor detectou veiculo durante fechamento");
      aguardandoFechamento = false;
    }
  }

  // -------------------------------------------------------------------------------
  // ATUALIZAÇÕES DE SAÍDA
  // -------------------------------------------------------------------------------
  atualizarServo(); // Move o servo se necessário
  atualizarLCD();   // Atualiza o display, se algo mudou
}

// =================================================================================== //
//                               FUNÇÕES DA CANCELA                                     //
// =================================================================================== //

// Muda o estado da cancela e registra a mudança no Monitor Serial.
void definirEstadoCancela(EstadoCancela novoEstado, const char* motivo) {
  if (novoEstado == estadoCancela) {
    return;
  }

  Serial.print("[");
  Serial.print(millis());
  Serial.print(" ms] Cancela: ");
  Serial.print(nomeEstadoCancela(estadoCancela));
  Serial.print(" -> ");
  Serial.print(nomeEstadoCancela(novoEstado));
  Serial.print(" | motivo: ");
  Serial.print(motivo);
  Serial.print(" | servo: ");
  Serial.print(posicaoCancela);
  Serial.print(" graus, destino: ");
  Serial.print(posicaoAlvo(novoEstado));
  Serial.println(" graus");

  estadoCancela = novoEstado;
}

// Converte o estado (enum) em texto, para exibir no Serial e no LCD
const char* nomeEstadoCancela(EstadoCancela estado) {
  switch (estado) {
    case CANCELA_FECHADA:
      return "FECHADA";
    case CANCELA_ABRINDO:
      return "ABRINDO";
    case CANCELA_ABERTA:
      return "ABERTA";
    case CANCELA_FECHANDO:
      return "FECHANDO";
  }
  return "DESCONHECIDO";
}

// Retorna para qual posição lógica a cancela deve ir em cada estado: ABRINDO/ABERTA -> 90 | FECHANDO/FECHADA -> 0
int posicaoAlvo(EstadoCancela estado) {
  return (estado == CANCELA_ABRINDO || estado == CANCELA_ABERTA) ? POSICAO_ABERTA : 0; // (condição ? valor_se_verdadeiro : valor_se_falso)
}

// Detecta quando algum sensor da cancela MUDA de estado (carro chegou ou saiu)
void registrarAlteracaoSensores() {
  if (sts_cancela_ent == ultimoSensorEntrada && sts_cancela_saida == ultimoSensorSaida) 
  {
  return;
  }

  // Imprime o novo estado dos sensores
  Serial.print("[");
  Serial.print(millis());
  Serial.print(" ms] Sensores alterados - entrada: ");
  Serial.print(sts_cancela_ent == LOW ? "DETECTADO" : "LIVRE");
  Serial.print(" | saida: ");
  Serial.print(sts_cancela_saida == LOW ? "DETECTADO" : "LIVRE");
  Serial.print(" | vagas livres: ");
  Serial.println(vagasLivres);

  // Caso especial: carro esperando na entrada, mas o estacionamento está lotado.
  if (estadoCancela == CANCELA_FECHADA && sts_cancela_ent == LOW && sts_cancela_saida == HIGH && vagasLivres == 0) 
  {
    Serial.println("Decisao: entrada aguardando; nao ha vagas livres.");
    lcdMostrarAviso("Sem vagas livres");
  }

  // Guarda o estado atual
  ultimoSensorEntrada = sts_cancela_ent;
  ultimoSensorSaida = sts_cancela_saida;
}

// Move o servo: 1 grau a cada INTERVALO_PASSO_SERVO (15 ms)
void atualizarServo() {
  unsigned long tempoAtual = millis();

  // Verifica se passaram 15 ms desde o último passo
  if (tempoAtual - ultimoPassoServo < INTERVALO_PASSO_SERVO) {
    return;
  }
  ultimoPassoServo = tempoAtual;

  // Abrindo: aumenta a posição até chegar a 90
  if (estadoCancela == CANCELA_ABRINDO) {
    if (posicaoCancela < POSICAO_ABERTA) {
      posicaoCancela++;
      escreverServo(posicaoCancela);
    }
    if (posicaoCancela >= POSICAO_ABERTA) {
      definirEstadoCancela(CANCELA_ABERTA, "servo chegou a posicao aberta");
    }
  }
  // Fechando: diminui a posição até chegar a 0
  else if (estadoCancela == CANCELA_FECHANDO) {
    if (posicaoCancela > 0) {
      posicaoCancela--;
      escreverServo(posicaoCancela);
    }
    if (posicaoCancela <= 0) {
      definirEstadoCancela(CANCELA_FECHADA, "servo chegou a posicao fechada");
      aguardandoFechamento = false;
    }
  }

  // Relatório do movimento do servo no monitor Serial
  if (posicaoCancela != ultimaPosicaoRelatada && (posicaoCancela % 15 == 0 || posicaoCancela == 0 || posicaoCancela == POSICAO_ABERTA)) 
  {
    Serial.print("[");
    Serial.print(millis());
    Serial.print(" ms] Movimento do servo: ");
    Serial.print(posicaoCancela);
    Serial.print("/");
    Serial.print(POSICAO_ABERTA);
    Serial.print(" graus | estado: ");
    Serial.println(nomeEstadoCancela(estadoCancela));
    ultimaPosicaoRelatada = posicaoCancela;
  }
}

// Converte a posição LÓGICA (0 = fechada, 90 = aberta) no ângulo REAL do servo
void escreverServo(int posicaoLogica) {
  int angulo = map(posicaoLogica, 0, POSICAO_ABERTA, SERVO_ANGULO_FECHADA, SERVO_ANGULO_ABERTA); //   map(valor, deMin, deMax, paraMin, paraMax) - Ex: posição 0 -> 90°, posição 45 -> 45°, posição 90 -> 0°
  cancela.write(angulo); // Envia o ângulo ao servo
}

// =================================================================================== //
//                                FUNÇÃO DAS VAGAS                                     //
// =================================================================================== //

// Lê o sensor de cada vaga, acende/apaga o LED correspondente e retorna quantas vagas estão livres.
int controleVagas() {
  int contadorVagas = 0;

  for (int i = 0; i < TOTAL_SENSORES; i++) {
    int estadoSensor = digitalRead(pins_sensores_vagas[i]);

    if (estadoSensor == HIGH) { // Sensor HIGH = LIVRE
      contadorVagas++;
      sts_vagas[i] = 1;
      digitalWrite(pins_LEDs[i], LOW);
    } else { // Sensor LOW = OCUPADA
      sts_vagas[i] = 0;
      digitalWrite(pins_LEDs[i], HIGH);
    }
  }
  return contadorVagas;
}

// =================================================================================== //
//                                  FUNÇÕES DO LCD                                     //
// =================================================================================== //

void lcdEscreverLinha(uint8_t linha, const char* texto) {
  char buffer[17];
  snprintf(buffer, sizeof(buffer), "%-16s", texto);

  if (strcmp(buffer, lcdConteudo[linha]) == 0) {
    return;
  }
  strcpy(lcdConteudo[linha], buffer);

  lcd.setCursor(0, linha);
  lcd.print(buffer);
}

// Mostra um aviso na linha 2 por DURACAO_AVISO milissegundos.
void lcdMostrarAviso(const char* texto) {
  strncpy(lcdAviso, texto, 16);
  lcdAviso[16] = '\0';
  inicioAviso = millis();
  avisoAtivo = true;
}

// Linha 1: vagas livres | Linha 2: estado da cancela (ou aviso temporário)
void atualizarLCD() {
  char texto[17];

  // Linha 1 - vagas
  if (vagasLivres == 0) {
    snprintf(texto, sizeof(texto), "Vagas: LOTADO");
  } else {
    snprintf(texto, sizeof(texto), "Vagas livres:%d/%d", vagasLivres, TOTAL_SENSORES);
  }
  lcdEscreverLinha(0, texto);

  // Linha 2 - aviso temporário ou estado da cancela
  if (avisoAtivo && millis() - inicioAviso < DURACAO_AVISO) {
    lcdEscreverLinha(1, lcdAviso);
  } else {
    avisoAtivo = false;
    snprintf(texto, sizeof(texto), "Cancela:%s", nomeEstadoCancela(estadoCancela));
    lcdEscreverLinha(1, texto);
  }
}
