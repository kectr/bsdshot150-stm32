/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "bdshot.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
TIM_HandleTypeDef htim1;
DMA_HandleTypeDef hdma_tim1_ch1;

/* USER CODE BEGIN PV */
uint16_t dshot_buffer[18];
uint16_t rx_dma_buffer[32];

// Decode edilen eRPM degeri (0 = gecersiz/hata)
volatile int32_t erpm_result = -1;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_TIM1_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
/* Tum DShot/BDShot fonksiyonlari Core/Src/bdshot.c icinde,
   arayuzu Core/Inc/bdshot.h dosyasinda tanimlidir. */
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_TIM1_Init();
  /* USER CODE BEGIN 2 */

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
/* USER CODE BEGIN WHILE */
/* USER CODE BEGIN WHILE */
  while (1)
  {
      // 1. HER ŞEYİ DURDUR (Debriyaja bas)
      TIM1->CR1 &= ~TIM_CR1_CEN;
      TIM1->CCER &= ~TIM_CCER_CC1E;
      DMA1_Channel2->CCR &= ~DMA_CCR_EN;

      // 2. BAYRAKLARI TEMİZLE
      DMA1->IFCR = DMA_IFCR_CGIF2; 
      TIM1->SR = ~(TIM_SR_UIF | TIM_SR_CC1IF); 

      // 3. PULL-UP'I KAPAT VE ÇIKIŞ YAP
      // Pindeki o asılı kalmayı (Pull-up) kesin olarak bitirmek için ODR bitini sıfırla
      GPIOA->BRR = GPIO_BRR_BR8; 
      // Pini tekrar Alternate Function Push-Pull yap
      GPIOA->CRH = (GPIOA->CRH & ~(0x0000000F)) | 0x0000000B;

      // 4. TIMER'I PWM MODUNA AL
      TIM1->CCMR1 = (TIM1->CCMR1 & ~TIM_CCMR1_CC1S); 
      TIM1->CCMR1 |= (TIM_CCMR1_OC1M_2 | TIM_CCMR1_OC1M_1 | TIM_CCMR1_OC1PE); 
      TIM1->CCER |= TIM_CCER_CC1E; 

      // 5. UPDATE EVENT (Gölge kaydedicileri donanıma yansıt ve sayacı sıfırla)
      TIM1->EGR = TIM_EGR_UG; 

// ==========================================================
      // PAKETİ HAZIRLA VE DOĞRUDAN DONANIMLA ATEŞLE
      // ==========================================================
      
      uint16_t my_packet = bdshot_create_packet(1048, 1);
      bdshot_prepare_dma_buffer(my_packet, dshot_buffer);

      // 6. DMA VE TİMER BAĞLANTISINI TAM OLARAK KUR (HAL'in yapmadığı işler)
      // Verinin gideceği donanım adresi (Timer 1 Kanal 1 Compare Register)
      DMA1_Channel2->CPAR = (uint32_t)&(TIM1->CCR1); 
      // Verinin alınacağı RAM adresi (Bizim DShot dizimiz)
      DMA1_Channel2->CMAR = (uint32_t)dshot_buffer;  
      // Gönderilecek eleman sayısı
      DMA1_Channel2->CNDTR = 18;                    

      // DMA Konfigürasyonunu Ez ve Yeniden Yaz:
      // - MINC: Hafıza adresini her adımda artır (Dizide ilerle)
      // - PSIZE_0 & MSIZE_0: Veriler 16-bit (Half-Word) boyutunda
      // - DIR: Yön RAM'den (Memory) Donanıma (Peripheral)
      // - TCIE: Transfer bitince Yön Değiştirme Kesmemizi (Turnaround ISR) tetikle!
      DMA1_Channel2->CCR = DMA_CCR_MINC | DMA_CCR_PSIZE_0 | DMA_CCR_MSIZE_0 | DMA_CCR_DIR | DMA_CCR_TCIE;

      // Timer 1 Kanal 1'e "DMA'yı Tetikleme" yetkisi ver (Bu olmadan veri akmaz!)
      TIM1->DIER |= TIM_DIER_CC1DE; 

      // 7. MOTORLARI ÇALIŞTIR!
      TIM1->BDTR |= TIM_BDTR_MOE;       // Advanced Timer Ana Çıkış Aktif (Asılı kalmayı çözer!)
      DMA1_Channel2->CCR |= DMA_CCR_EN; // DMA'yı Başlat
      TIM1->CR1 |= TIM_CR1_CEN;         // Timer'ı Başlat
      
      // NOT: Analizörde sinyali rahat yakalamak için geçici olarak tekrar 1000 ms yapalım. 
      // Sinyalin doğruluğunu onaylayınca PID döngüsü hızı olan 1 ms'ye geri çekeriz.
      HAL_Delay(1);

      // ==========================================================
      // TELEMETRI DECODE - İSTEDİĞİNDE ÇAĞIR, IRQ KARIŞMAZ
      // ==========================================================
      // ESC cevabı için kısa bekleme (~100us yeterli, biz 1ms bekliyoruz zaten)
      // Kaç kenar yakalandı? DMA başlarken CNDTR=32 idi, kalan değeri çıkar.
      int edge_count = 32 - (int)DMA1_Channel2->CNDTR;

      if (edge_count >= 2) {
          // bdshot_decode_erpm ihtiyacın olduğu her an çağrılabilir.
          // IRQ'ya bağlı değil, tamamen polling tabanlı.
          erpm_result = bdshot_decode_erpm(rx_dma_buffer, edge_count);
          // erpm_result >= 0  → geçerli eRPM değeri (elektriksel RPM)
          // erpm_result == -1 → decode hatası (CRC yanlış veya yetersiz kenar)
          // erpm_result == 0  → motor durmuş
          //
          // Gerçek RPM'e çevirmek için (motor kutup sayısına göre):
          //   int32_t rpm = erpm_result / (MOTOR_POLES / 2);
      }

    /* USER CODE END WHILE */
      
    /* USER CODE END WHILE */
  /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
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

  /** Initializes the CPU, AHB and APB buses clocks
  */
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

/**
  * @brief TIM1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM1_Init(void)
{

  /* USER CODE BEGIN TIM1_Init 0 */

  /* USER CODE END TIM1_Init 0 */

  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};
  TIM_BreakDeadTimeConfigTypeDef sBreakDeadTimeConfig = {0};

  /* USER CODE BEGIN TIM1_Init 1 */

  /* USER CODE END TIM1_Init 1 */
  htim1.Instance = TIM1;
  htim1.Init.Prescaler = 0;
  htim1.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim1.Init.Period = 479;
  htim1.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim1.Init.RepetitionCounter = 0;
  htim1.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_PWM_Init(&htim1) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim1, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigOC.OCMode = TIM_OCMODE_PWM1;
  sConfigOC.Pulse = 0;
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCNPolarity = TIM_OCNPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  sConfigOC.OCIdleState = TIM_OCIDLESTATE_RESET;
  sConfigOC.OCNIdleState = TIM_OCNIDLESTATE_RESET;
  if (HAL_TIM_PWM_ConfigChannel(&htim1, &sConfigOC, TIM_CHANNEL_1) != HAL_OK)
  {
    Error_Handler();
  }
  sBreakDeadTimeConfig.OffStateRunMode = TIM_OSSR_DISABLE;
  sBreakDeadTimeConfig.OffStateIDLEMode = TIM_OSSI_DISABLE;
  sBreakDeadTimeConfig.LockLevel = TIM_LOCKLEVEL_OFF;
  sBreakDeadTimeConfig.DeadTime = 0;
  sBreakDeadTimeConfig.BreakState = TIM_BREAK_DISABLE;
  sBreakDeadTimeConfig.BreakPolarity = TIM_BREAKPOLARITY_HIGH;
  sBreakDeadTimeConfig.AutomaticOutput = TIM_AUTOMATICOUTPUT_DISABLE;
  if (HAL_TIMEx_ConfigBreakDeadTime(&htim1, &sBreakDeadTimeConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM1_Init 2 */

  /* USER CODE END TIM1_Init 2 */
  HAL_TIM_MspPostInit(&htim1);

}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{

  /* DMA controller clock enable */
  __HAL_RCC_DMA1_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA1_Channel2_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Channel2_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(DMA1_Channel2_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
