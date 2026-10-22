// ---------------------------------------------------------------------------------- //
// PROJETO UERGS PORTAS ABERTAS - SISTEMA DE ESTACIONAMENTO AUTOMÁTICO COM ARDUINO    //
// ---------------------------------------------------------------------------------- //

#include <Servo.h>
#include <Arduino.h>

Servo cancela;

enum EstadoCancela {
  CANCELA_FECHADA,
  CANCELA_ABRINDO,
  CANCELA_ABERTA,
  CANCELA_FECHANDO
};

#define pin_sensor1_cancela A0
#define pin_sensor2_cancela A1
#define pin_cancela 13
#define TOTAL_SENSORES 3

const int pins_sensores_vagas[TOTAL_SENSORES] = {2, 3, 4};
const int pins_LEDs[TOTAL_SENSORES] = {7, 8, 9};

int vagasLivres = 0;
EstadoCancela estadoCancela = CANCELA_FECHADA;
int posicaoCancela = 0;
int sts_cancela_ent = 0, sts_cancela_saida = 0;
int sts_vagas[TOTAL_SENSORES];

unsigned long tempoAnterior = 0;
const unsigned long INTERVALO_LEITURA = 500;

unsigned long inicioSensoresLivres = 0;
bool aguardandoFechamento = false;
const unsigned long TEMPO_SEGURO_FECHAMENTO = 1500; // Ajustado para 1.5s (mais prático)

unsigned long ultimoPassoServo = 0;
const unsigned long INTERVALO_PASSO_SERVO = 15;
const int POSICAO_ABERTA = 90;
int ultimaPosicaoRelatada = -1;
int ultimoSensorEntrada = HIGH;
int ultimoSensorSaida = HIGH;

int vagasAnterior = -1;

void atualizarServo();
void definirEstadoCancela(EstadoCancela novoEstado, const char* motivo);
void registrarAlteracaoSensores();
const char* nomeEstadoCancela(EstadoCancela estado);
int posicaoAlvo(EstadoCancela estado);
int controleVagas();

void setup() {
  Serial.begin(9600);
  
  for (int i = 0; i < TOTAL_SENSORES; i++) {
    pinMode(pins_sensores_vagas[i], INPUT);
    pinMode(pins_LEDs[i], OUTPUT);
  }
  pinMode(pin_sensor1_cancela, INPUT);
  pinMode(pin_sensor2_cancela, INPUT);

  ultimoSensorEntrada = digitalRead(pin_sensor1_cancela);
  ultimoSensorSaida = digitalRead(pin_sensor2_cancela);

  cancela.attach(pin_cancela);
  cancela.write(posicaoCancela);

  Serial.println("Sistema iniciado. Cancela fechada; servo na posicao 0 graus.");
  Serial.print("Sensores iniciais - entrada: ");
  Serial.print(ultimoSensorEntrada == LOW ? "DETECTADO" : "LIVRE");
  Serial.print(" | saida: ");
  Serial.println(ultimoSensorSaida == LOW ? "DETECTADO" : "LIVRE");
}

void loop() {
  unsigned long tempoAtual = millis();

  // LEITURA PERIÓDICA DAS VAGAS (A cada 500ms)
  if (tempoAtual - tempoAnterior >= INTERVALO_LEITURA) {
    tempoAnterior = tempoAtual;

    vagasLivres = controleVagas();

    if (vagasLivres != vagasAnterior) {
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
        Serial.println(sts_vagas[i] == 1 ? "[ LIVRE ]" : "[ OCUPADA ]");
      }
      Serial.println("====================================\n");

      vagasAnterior = vagasLivres; // Atualização movida para dentro do bloco
    }
  }
  
  // LÓGICA DE CONTROLE DA CANCELA
  sts_cancela_ent = digitalRead(pin_sensor1_cancela);
  sts_cancela_saida = digitalRead(pin_sensor2_cancela);

  registrarAlteracaoSensores();

  bool sensoresLivres = (sts_cancela_ent == HIGH && sts_cancela_saida == HIGH);

  // MÁQUINA DE ESTADOS DA CANCELA
  if (estadoCancela == CANCELA_FECHADA) {
    if ((sts_cancela_ent == LOW && vagasLivres > 0) || sts_cancela_saida == LOW) {
      const char* motivo = sts_cancela_saida == LOW
          ? "veiculo detectado na saida"
          : "veiculo detectado na entrada e ha vaga";
      definirEstadoCancela(CANCELA_ABRINDO, motivo);
      aguardandoFechamento = false;
    }
  }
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
  else if (estadoCancela == CANCELA_FECHANDO) {
    if (!sensoresLivres) {
      definirEstadoCancela(CANCELA_ABRINDO, "sensor detectou veiculo durante fechamento");
      aguardandoFechamento = false;
    }
  }

  atualizarServo();
}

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

const char* nomeEstadoCancela(EstadoCancela estado) {
  switch (estado) {
    case CANCELA_FECHADA: return "FECHADA";
    case CANCELA_ABRINDO: return "ABRINDO";
    case CANCELA_ABERTA: return "ABERTA";
    case CANCELA_FECHANDO: return "FECHANDO";
  }
  return "DESCONHECIDO";
}

int posicaoAlvo(EstadoCancela estado) {
  return (estado == CANCELA_ABRINDO || estado == CANCELA_ABERTA)
      ? POSICAO_ABERTA
      : 0;
}

void registrarAlteracaoSensores() {
  if (sts_cancela_ent == ultimoSensorEntrada &&
      sts_cancela_saida == ultimoSensorSaida) {
    return;
  }

  Serial.print("[");
  Serial.print(millis());
  Serial.print(" ms] Sensores alterados - entrada: ");
  Serial.print(sts_cancela_ent == LOW ? "DETECTADO" : "LIVRE");
  Serial.print(" | saida: ");
  Serial.print(sts_cancela_saida == LOW ? "DETECTADO" : "LIVRE");
  Serial.print(" | vagas livres: ");
  Serial.println(vagasLivres);

  if (estadoCancela == CANCELA_FECHADA &&
      sts_cancela_ent == LOW &&
      sts_cancela_saida == HIGH &&
      vagasLivres == 0) {
    Serial.println("Decisao: entrada aguardando; nao ha vagas livres.");
  }

  ultimoSensorEntrada = sts_cancela_ent;
  ultimoSensorSaida = sts_cancela_saida;
}

void atualizarServo() {
  unsigned long tempoAtual = millis();

  if (tempoAtual - ultimoPassoServo < INTERVALO_PASSO_SERVO) {
    return;
  }
  ultimoPassoServo = tempoAtual;

  if (estadoCancela == CANCELA_ABRINDO) {
    if (posicaoCancela < POSICAO_ABERTA) {
      posicaoCancela++;
      cancela.write(posicaoCancela);
    }
    if (posicaoCancela >= POSICAO_ABERTA) {
      definirEstadoCancela(CANCELA_ABERTA, "servo chegou a posicao aberta");
    }
  }
  else if (estadoCancela == CANCELA_FECHANDO) {
    if (posicaoCancela > 0) {
      posicaoCancela--;
      cancela.write(posicaoCancela);
    }
    if (posicaoCancela <= 0) {
      definirEstadoCancela(CANCELA_FECHADA, "servo chegou a posicao fechada");
      aguardandoFechamento = false;
    }
  }

  if (posicaoCancela != ultimaPosicaoRelatada &&
      (posicaoCancela % 15 == 0 ||
       posicaoCancela == 0 ||
       posicaoCancela == POSICAO_ABERTA)) {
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