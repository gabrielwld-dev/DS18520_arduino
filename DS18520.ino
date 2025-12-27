//Global variables
uint8_t presence_pulse = 1;
uint8_t initializationFinished = 0;
uint8_t writingFinished = 0;
uint8_t readingFinished = 0;
uint8_t readPulse = 0;
uint8_t readValue[8];
uint8_t sequenceIndex = 0;
uint8_t commandIndex = 0;
uint8_t propertyIndex = 0;

//Defines
#define COMM 11 //1 wire communication pin
  //INITIALIZATION PHASE
#define RESET_PULSE_TIME 500 //minimum 480us
#define DS18B20_WAIT_RISING_EDGE_TIME 60//60us
  //WRITE/READ TIME SLOTS
#define DS18B20_WRITE_0_TIME_SLOT 60 //at least 60us (60 - 120us)
#define DS18B20_WRITE_1_TIME_SLOT 5 //within 15us
#define DS18B20_WRITE_RECOVERY_TIME_SLOT 2 //minimum of 1us

#define DS18B20_GENERATE_READ_TIME_SLOT 1 //minimum of 1us
#define DS18B20_READ_TIME_SLOT 1 //valid 15us after falling edge
#define DS18B20_READ_TIME 60 //total read time 60us
#define DS18B20_READ_RECOVERY_TIME_SLOT 1 //minimum of 1us

  //TIMER defines
#define TIMER_NOT_EXPIRED 0
#define TIMER_EXPIRED 1
#define TIMER_NOT_STARTED 0
#define TIMER_STARTED 1

  //structs
  struct TimerS {
    unsigned long startTime;
    uint8_t isStarted;
  };
  TimerS timer1 = {0, TIMER_NOT_STARTED};
  TimerS timer2 = {0, TIMER_NOT_STARTED};

  //enums
enum Main_State {
  INITIALIZATION = 0,
  WRITE_COMMAND = 1,
  READ_DATA = 2,
  CRC_CALC = 3
};

enum INIT_State {
  MASTER_RESET_PULSE = 0,
  MASTER_RELEASE = 1,
  PRESENCE_WAIT_TIME = 2,
  UNDEFINED = 15
};

enum COMMAND_State {
  COMMAND_ID = 1,
  WRITE_0_BIT = 2,
  WRITE_1_BIT = 3,
  WRITE_WAIT_TIME = 4,
  FINISHED = 15
};

enum COMMAND_Read_State {
  READ_GENERATE = 1,
  READ_BIT = 2,
  READ_WAIT_TIME = 3,
  READ_FINISHED = 15
};

Main_State main_state = INITIALIZATION;
INIT_State reset_state = MASTER_RESET_PULSE;
COMMAND_State commandWrite = COMMAND_ID;
COMMAND_Read_State commandRead = READ_GENERATE;

//LIST OF COMMANDS
#define NO_CMD 0
#define MASTER_RESET 1
#define READ_ROM 0x33
#define SKIP_ROM 0xCC
#define CONVERT_T 0x44
#define READ_SCRATCHPAD 0xBE

//COMMAND TYPES
#define READ_DATA_YES 1 //read data after sending the command
#define READ_DATA_NO 0 //do not read data after sending the command

struct CommandProperty {
  uint8_t command;
  uint8_t commandType;
  uint8_t bytes;
};

CommandProperty prop[] = {
  {READ_ROM, READ_DATA_YES, 8*8},
  {SKIP_ROM, READ_DATA_NO, 0},
  {CONVERT_T, READ_DATA_NO, 0},
  {READ_SCRATCHPAD, READ_DATA_YES, 9*8},
};

struct sequence {
  uint8_t commandSequence[5];
};

sequence Sequence[] = {
  {MASTER_RESET, READ_ROM, NO_CMD, NO_CMD, NO_CMD},
  //{MASTER_RESET, SKIP_ROM, READ_SCRATCHPAD, NO_CMD, NO_CMD},
  //{MASTER_RESET, SKIP_ROM, CONVERT_T, MASTER_RESET, READ_SCRATCHPAD},
};

void setup() {
  // put your setup code here, to run once:
  Serial.begin(9600);
  DDRB |= (1 << 3);//pinMode(COMM, OUTPUT);
  DDRD |= (1 << DDD3);   // Set PD3 as output
  PORTB |= (1 << 3);//digitalWrite(COMM, HIGH);
  TCCR1A = 0;           // Normal mode
  TCCR1B = (1 << CS10); // Prescaler = 1 → 16 MHz → 1 tick = 62.5 ns
  TCNT1 = 0;            // Reset counter
}

void loop() {
  // put your main code here, to run repeatedly:
  if(sequenceIndex < (sizeof(Sequence) / sizeof(Sequence[0])))
  {
    for(sequenceIndex = 0; sequenceIndex < (sizeof(Sequence) / sizeof(Sequence[0])); sequenceIndex++)
    {
      for(commandIndex = 0; commandIndex < sizeof(Sequence[sequenceIndex]); commandIndex++ )
      {
        if(Sequence[sequenceIndex].commandSequence[commandIndex] != NO_CMD)
        {
          if((Sequence[sequenceIndex].commandSequence[commandIndex] == MASTER_RESET) && (initializationFinished == 0))
          {
            while(initializationFinished == 0)
            {
              initializationPulse();
            }
          }
          else
          {
            initializationFinished = 0;
            while(writingFinished == 0)
            {
              writeData(Sequence[sequenceIndex].commandSequence[commandIndex]);
            }
            if(writingFinished == 1)
            {
              writingFinished = 0;
              readingFinished = 0;
              for(propertyIndex = 0; propertyIndex < (sizeof(prop) / sizeof(prop[0])); propertyIndex++)
              {
                if(Sequence[sequenceIndex].commandSequence[commandIndex] == prop[propertyIndex].command)
                {
                  if(prop[propertyIndex].commandType == READ_DATA_YES)
                  {
                    noInterrupts();
                    while(readingFinished == 0)
                    {
                      readData(prop[propertyIndex].bytes);
                    }
                    interrupts();
                    crcCalculation(readValue, sizeof(readValue)); //calculate crc against the received crc from DS18B20
                  }
                }
              }
            }
          }
        }
      }
    }
  }
for (uint8_t i = 0; i < 8; i++)
  {
    Serial.print("Byte ");
    Serial.println(i);
    Serial.println(readValue[i], HEX);
  }
}

void initializationPulse(void)
{
  switch(reset_state)
  {
    case MASTER_RESET_PULSE:
    PORTD |= (1 << PORTD3); //set to high
      if(timer(&timer1, RESET_PULSE_TIME) == TIMER_EXPIRED)
      {
        reset_state = MASTER_RELEASE;
      }
      else
      {
        DDRB |= (1 << 3);//pinMode(COMM, OUTPUT);
        PORTB &= ~(1 << 3); //digitalWrite(COMM, LOW);
      }
    break;
    case MASTER_RELEASE:
        DDRB &= ~(1 << 3); //pinMode(COMM, INPUT);
        if(timer(&timer1, DS18B20_WAIT_RISING_EDGE_TIME) == TIMER_EXPIRED)
        {
          presence_pulse = (PINB & (1 << 3)) ? 1 : 0; //presence_pulse = digitalRead(COMM);
          reset_state = PRESENCE_WAIT_TIME;
        }
    break;
    case PRESENCE_WAIT_TIME:
        if(timer(&timer1, RESET_PULSE_TIME) == TIMER_EXPIRED)
        {
          initializationFinished = 1;
          PORTD &= ~(1 << PORTD3); //set to high
          reset_state = MASTER_RESET_PULSE;
        }
    break;
    default:
    break;
  }
}

void writeData(uint8_t byteval)
{
  uint8_t currentbit = 0;
  static uint8_t bbit = 0;

  switch (commandWrite)
  {
    case COMMAND_ID:

      if (bbit < 8)
      {
        currentbit = (byteval >> bbit) & 1;
        if (currentbit == 0)
        {
          commandWrite = WRITE_0_BIT;
        }
        else
        {
          commandWrite = WRITE_1_BIT;
        }
        bbit++;
      }
      else
      {
        bbit = 0;
        writingFinished = 1;
        commandWrite = COMMAND_ID;
      }
    break;
    case WRITE_0_BIT:
      DDRB |= (1 << 3); //pinMode(COMM, OUTPUT);
      PORTB &= ~(1 << 3); //digitalWrite(COMM, LOW);

      if(timer(&timer1, DS18B20_WRITE_0_TIME_SLOT) == TIMER_EXPIRED)
      {
        DDRB &= ~(1 << 3); //pinMode(COMM, INPUT);
        commandWrite = COMMAND_ID;
      }
    break;
    case WRITE_1_BIT:
      DDRB |= (1 << 3); //pinMode(COMM, OUTPUT);
      PORTB &= ~(1 << 3); //digitalWrite(COMM, LOW);

      if(timer(&timer1, DS18B20_WRITE_1_TIME_SLOT) == TIMER_EXPIRED)
      {
        DDRB &= ~(1 << 3); //pinMode(COMM, INPUT);
        commandWrite = WRITE_WAIT_TIME;
      }
    break;
    case WRITE_WAIT_TIME:
      if(timer(&timer1, DS18B20_WRITE_0_TIME_SLOT) == TIMER_EXPIRED)
      {
        commandWrite = COMMAND_ID;
      }
    break;
    default:
    break;
  }
}

void readData(uint8_t val)
{
  static uint8_t readcurrentbit = 0;
  uint8_t byteIndex = 0;
  uint8_t bitIndex  = 0;

  switch (commandRead)
  {
    case READ_GENERATE:  //the master must generate read time slots immediately after issuing a Read Scratchpad [BEh] or Read Power Supply [B4h]
      DDRB |= (1 << 3); //pinMode(COMM, OUTPUT);
      PORTB &= ~(1 << 3); //digitalWrite(COMM, LOW);
      PORTD |= (1 << PORTD3); //set to high
      if(timer(&timer1, DS18B20_GENERATE_READ_TIME_SLOT) == TIMER_EXPIRED)
      {
        PORTD &= ~(1 << PORTD3);  //set to low
        DDRB &= ~(1 << 3); //pinMode(COMM, INPUT);
        commandRead = READ_BIT;
      }
    break;
    case READ_BIT:
      PORTD |= (1 << PORTD3); //set to high
      if(timer(&timer1, DS18B20_READ_TIME_SLOT) == TIMER_EXPIRED)
      {
        PORTD &= ~(1 << PORTD3);  //set to low
        readPulse = (PINB & (1 << 3)) ? 1 : 0; //readPulse = digitalRead(COMM);

        byteIndex = readcurrentbit / 8; //byte array indexing (0-7)
        bitIndex  = readcurrentbit % 8; //bit of current byte (0-7)

        readValue[byteIndex] |= (readPulse << bitIndex); //LSB first
        readcurrentbit++;

        commandRead = READ_WAIT_TIME;
      }
    break;
    case READ_WAIT_TIME:
      if(timer(&timer1, DS18B20_READ_TIME) == TIMER_EXPIRED)
      {
        if(readcurrentbit < val)
        {
          commandRead = READ_GENERATE;
        }
        else
        {
          readingFinished = 1;
          commandRead = READ_GENERATE;
          readcurrentbit = 0;
        }
      }
    break;
    default:
    break;
  }
}

//Timer function
//parameters: 
//in: duration (timer duration)
//return: timerexpired (timer expired (1) or not expired (0))
uint8_t timer(TimerS *t, unsigned long duration)
{
  uint8_t timerExpired = TIMER_NOT_EXPIRED; //local variable with actual state of timer expiration

  if(t->isStarted == TIMER_NOT_STARTED) //check if the timer was not started before
  {
    t->startTime = TCNT1; //load actual time
    t->isStarted = TIMER_STARTED; //timer is started
  }

  uint16_t elapsed = (uint16_t)(TCNT1 - t->startTime);

  if(elapsed >= (duration * 16)) //coompare actual time (millis()) with the last stored time and check if the specific duration is elapsed
  {
    timerExpired = TIMER_EXPIRED; //timer expired
    t->isStarted = TIMER_NOT_STARTED; //timer stopped
  }
  else
  {
    timerExpired = TIMER_NOT_EXPIRED; //timer not expired
  }
  return timerExpired; //return actual state of timer expiration
}

void crcCalculation(uint8_t *data, uint8_t len)
{
  uint8_t crc = 0;
  uint8_t curbit = 0;
  uint8_t pol = 0x8C;

  for (int j = 0; j < (len - 1); j++)
  {
    crc ^= data[j];
    for (int k = 0; k < 8; k++)
    {
      curbit = crc & 1;
      crc = crc >> 1;

      if(curbit == 1)
      {
        crc ^= pol;
      }
    }
  }
  Serial.println(crc);
  if(data[7] == crc)
  {
    //data are valid
    Serial.println("data valid");
  }
  else
  {
    //data not valid
    Serial.println("data not valid");
  }
}