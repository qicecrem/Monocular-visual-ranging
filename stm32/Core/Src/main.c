/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "oled.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define K_FACTOR 0.0035f   // 固定标定因子（实际尺寸 = K_FACTOR * 像素尺寸 * 距离）
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c1;

TIM_HandleTypeDef htim3;

UART_HandleTypeDef huart1;
UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */
// 超声波相关变量
volatile uint32_t ultrasonic_rising = 0;
volatile uint32_t ultrasonic_falling = 0;
volatile uint8_t  ultrasonic_capture_state = 0;
volatile uint8_t  ultrasonic_measurement_done = 0;
volatile float    ultrasonic_distance_cm = -1.0f;

// K210 检测结果
typedef struct {
  uint16_t x, y, w, h;
  uint8_t class_id;
  char conf_str[10];  // 置信度字符串
  char label[16];     // 标签字符串
} DetectResult_t;
volatile DetectResult_t g_detection = {0};
volatile uint8_t g_new_detection = 0;

// 串口1接收缓冲区（K210数据）
uint8_t uart1_rx_buffer[128];
uint8_t uart1_rx_index = 0;
volatile uint8_t uart1_rx_flag = 0;

// 按键触发与定格标志
static uint8_t force_measure = 0;
static uint8_t freeze = 0;   // 0:正常更新，1:画面定格
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_I2C1_Init(void);
static void MX_TIM3_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_USART2_UART_Init(void);
/* USER CODE BEGIN PFP */
void OLED_UpdateDisplay(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
void delay_us(uint32_t us)
{
  uint32_t ticks = us * 72;
  while(ticks--) __NOP();
}

int __io_putchar(int ch)
{
  HAL_UART_Transmit(&huart2, (uint8_t*)&ch, 1, HAL_MAX_DELAY);
  return ch;
}

void Ultrasonic_TriggerNow(void)
{
  if (ultrasonic_capture_state != 0) {
    HAL_TIM_IC_Stop_IT(&htim3, TIM_CHANNEL_1);
    ultrasonic_capture_state = 0;
  }
  __HAL_TIM_SET_COUNTER(&htim3, 0);
  __HAL_TIM_SET_CAPTUREPOLARITY(&htim3, TIM_CHANNEL_1, TIM_ICPOLARITY_RISING);
  __HAL_TIM_CLEAR_IT(&htim3, TIM_IT_CC1);

  HAL_GPIO_WritePin(trig_GPIO_Port, trig_Pin, GPIO_PIN_SET);
  delay_us(15);
  HAL_GPIO_WritePin(trig_GPIO_Port, trig_Pin, GPIO_PIN_RESET);
  delay_us(50);

  ultrasonic_measurement_done = 0;
  ultrasonic_capture_state = 0;
  __HAL_TIM_CLEAR_IT(&htim3, TIM_IT_CC1);
  HAL_TIM_IC_Start_IT(&htim3, TIM_CHANNEL_1);
}

// ===== OLED显示更新函数 =====
void OLED_UpdateDisplay(void)
{
    char str[64];
    OLED_Clear();

    if (g_new_detection) {
        // 安全拼接字符串，绝不会出现解析错误导致的 0.0
        sprintf(str, "%s:%s", g_detection.label, g_detection.conf_str);
        OLED_ShowString(0, 0, str);

        sprintf(str, "PX:%hu %hu", g_detection.w, g_detection.h);
        OLED_ShowString(0, 2, str);

        if (ultrasonic_distance_cm > 0) {
            float actual_w = K_FACTOR * g_detection.w * ultrasonic_distance_cm;
            float actual_h = K_FACTOR * g_detection.h * ultrasonic_distance_cm;
            int w_int = (int)(actual_w * 10 + 0.5f);
            int h_int = (int)(actual_h * 10 + 0.5f);
            int w_int_part = w_int / 10;
            int w_frac_part = (w_int % 10) >= 0 ? (w_int % 10) : -(w_int % 10);
            int h_int_part = h_int / 10;
            int h_frac_part = (h_int % 10) >= 0 ? (h_int % 10) : -(h_int % 10);
            sprintf(str, "CM:%d.%d %d.%d", w_int_part, w_frac_part, h_int_part, h_frac_part);
        } else {
            sprintf(str, "CM:-- --");
        }
        OLED_ShowString(0, 3, str);
    } else {
        OLED_ShowString(0, 0, "No Detection");
        OLED_ShowString(0, 2, "PX:-- --");
        OLED_ShowString(0, 3, "CM:-- --");
    }

    if (ultrasonic_distance_cm > 0) {
        int d = (int)(ultrasonic_distance_cm * 10);
        int d_int = d / 10;
        int d_frac = (d % 10) >= 0 ? (d % 10) : -(d % 10);
        sprintf(str, "Dist:%d.%dcm", d_int, d_frac);
    } else {
        sprintf(str, "Dist:--cm");
    }
    OLED_ShowString(0, 5, str);

    OLED_Refresh();
}
/* USER CODE END 0 */

int main(void)
{
  HAL_Init();
  SystemClock_Config();
  MX_GPIO_Init();
  MX_I2C1_Init();
  MX_TIM3_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();

  /* USER CODE BEGIN 2 */
  HAL_Delay(10);
  OLED_Init();
  OLED_Clear();

  HAL_UART_Receive_IT(&huart1, &uart1_rx_buffer[0], 1);
  printf("System started. Fixed K factor = %.2f\r\n", K_FACTOR);
  HAL_Delay(500);
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
   
    if (uart1_rx_flag == 1) {
        // 使用标准 int 接收，避免 newlib-nano 的类型兼容问题
        int tx, ty, tw, th, tid;
        char tconf[10] = {0};
        char tlabel[16] = {0};

        // 强力正则：%9[^:] 读到冒号前，%15[^,\r\n] 读到逗号或换行前（自动丢弃其它目标和脏字符）
        int parsed = sscanf((char*)uart1_rx_buffer, "%d:%d:%d:%d:%d:%9[^:]:%15[^,\r\n]",
                            &tx, &ty, &tw, &th, &tid, tconf, tlabel);

        if (parsed >= 7) {
            g_detection.x = tx;
            g_detection.y = ty;
            g_detection.w = tw;
            g_detection.h = th;
            g_detection.class_id = tid;
            strcpy((char*)g_detection.conf_str, tconf);
            strcpy((char*)g_detection.label, tlabel);
            g_new_detection = 1;
        }

        uart1_rx_index = 0;
        uart1_rx_flag = 0;
        HAL_UART_Receive_IT(&huart1, &uart1_rx_buffer[0], 1);
    }

    
    static uint8_t last_key_state = GPIO_PIN_SET; // 默认高电平(未按下)
    uint8_t current_key_state = HAL_GPIO_ReadPin(key_GPIO_Port, key_Pin);

    // 只有在发生“下降沿”（上次未按，这次按下）时才处理
    if (current_key_state == GPIO_PIN_RESET && last_key_state == GPIO_PIN_SET) {
        static uint32_t last_key_tick = 0;
        // 50ms 纯粹物理去抖
        if (HAL_GetTick() - last_key_tick > 50) {
            last_key_tick = HAL_GetTick();

            freeze = !freeze;
            force_measure = 1;

            if (ultrasonic_capture_state == 0) {
                Ultrasonic_TriggerNow();
            }
            printf("Key pressed: freeze=%d\r\n", freeze);
        }
    }
    last_key_state = current_key_state; // 更新按键历史状态

    // =========================================================================
    //  超声波测距逻辑
    // =========================================================================
    static uint32_t last_ultrasonic = 0;
    static uint8_t is_measuring = 0;

    if (!freeze && HAL_GetTick() - last_ultrasonic >= 200 && ultrasonic_capture_state == 0) {
        last_ultrasonic = HAL_GetTick();
        is_measuring = 1;
        Ultrasonic_TriggerNow();
    }

    if (ultrasonic_measurement_done) {
        ultrasonic_measurement_done = 0;
        is_measuring = 0;
        if (!freeze || force_measure) {
             printf("Distance: %.1f cm\r\n", ultrasonic_distance_cm);
        }
    } else if (is_measuring && (HAL_GetTick() - last_ultrasonic > 50)) {
        is_measuring = 0;
        HAL_TIM_IC_Stop_IT(&htim3, TIM_CHANNEL_1);
        ultrasonic_capture_state = 0;
    }

    // =========================================================================
    //  OLED 刷新逻辑
    // =========================================================================
    static uint32_t last_oled = 0;

    if (force_measure) {
        OLED_UpdateDisplay();
        last_oled = HAL_GetTick();
        force_measure = 0;
    }
    else if (!freeze && (HAL_GetTick() - last_oled >= 500)) {
        OLED_UpdateDisplay();
        last_oled = HAL_GetTick();
    }

    HAL_Delay(5);
    /* USER CODE END WHILE */
  }
}

// -----------------------------------------------------------------------------
// 系统底层初始化函数（保持你的原样）
// -----------------------------------------------------------------------------
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
}

static void MX_I2C1_Init(void)
{
  hi2c1.Instance = I2C1;
  hi2c1.Init.ClockSpeed = 400000;
  hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
  hi2c1.Init.OwnAddress1 = 0;
  hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
  hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
  hi2c1.Init.OwnAddress2 = 0;
  hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
  hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
  if (HAL_I2C_Init(&hi2c1) != HAL_OK)
  {
    Error_Handler();
  }
}

static void MX_TIM3_Init(void)
{
  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_IC_InitTypeDef sConfigIC = {0};

  htim3.Instance = TIM3;
  htim3.Init.Prescaler = 71;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 65535;
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_IC_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigIC.ICPolarity = TIM_INPUTCHANNELPOLARITY_RISING;
  sConfigIC.ICSelection = TIM_ICSELECTION_DIRECTTI;
  sConfigIC.ICPrescaler = TIM_ICPSC_DIV1;
  sConfigIC.ICFilter = 0;
  if (HAL_TIM_IC_ConfigChannel(&htim3, &sConfigIC, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
}

static void MX_USART1_UART_Init(void)
{
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 115200;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK)
  {
    Error_Handler();
  }
}

static void MX_USART2_UART_Init(void)
{
  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }
}

static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  HAL_GPIO_WritePin(trig_GPIO_Port, trig_Pin, GPIO_PIN_RESET);

  GPIO_InitStruct.Pin = key_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(key_GPIO_Port, &GPIO_InitStruct);

  GPIO_InitStruct.Pin = trig_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(trig_GPIO_Port, &GPIO_InitStruct);
}

/* USER CODE BEGIN 4 */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART1) {
        uint8_t data = uart1_rx_buffer[uart1_rx_index];
        if (data == '\n') {
            uart1_rx_buffer[uart1_rx_index] = '\0';
            uart1_rx_flag = 1;
        } else {
            if (uart1_rx_index < sizeof(uart1_rx_buffer) - 1) {
                uart1_rx_index++;
            } else {
                uart1_rx_index = 0;
            }
            HAL_UART_Receive_IT(&huart1, &uart1_rx_buffer[uart1_rx_index], 1);
        }
    }
}

void HAL_TIM_IC_CaptureCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance == TIM3 && htim->Channel == HAL_TIM_ACTIVE_CHANNEL_1) {
    if (ultrasonic_capture_state == 0) {
      ultrasonic_rising = HAL_TIM_ReadCapturedValue(htim, TIM_CHANNEL_1);
      HAL_TIM_IC_Stop_IT(htim, TIM_CHANNEL_1);
      __HAL_TIM_SET_CAPTUREPOLARITY(htim, TIM_CHANNEL_1, TIM_ICPOLARITY_FALLING);
      __HAL_TIM_CLEAR_IT(htim, TIM_IT_CC1);
      HAL_TIM_IC_Start_IT(htim, TIM_CHANNEL_1);
      ultrasonic_capture_state = 1;
    } else if (ultrasonic_capture_state == 1) {
      ultrasonic_falling = HAL_TIM_ReadCapturedValue(htim, TIM_CHANNEL_1);
      HAL_TIM_IC_Stop_IT(htim, TIM_CHANNEL_1);
      uint32_t pulse;
      if (ultrasonic_falling >= ultrasonic_rising) {
        pulse = ultrasonic_falling - ultrasonic_rising;
      } else {
        pulse = (htim->Init.Period - ultrasonic_rising) + ultrasonic_falling + 1;
      }
      if (pulse > 150) {
        ultrasonic_distance_cm = pulse / 58.0f;
        ultrasonic_measurement_done = 1;
      }
      ultrasonic_capture_state = 0;
    }
  }
}
/* USER CODE END 4 */

void Error_Handler(void)
{
  __disable_irq();
  while (1)
  {
  }
}

#ifdef  USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
}
#endif /* USE_FULL_ASSERT */