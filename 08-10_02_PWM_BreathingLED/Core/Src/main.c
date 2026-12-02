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
#include "tim.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

#define LED_MAX               800U

#define KEY_FILTER_COUNT      20U
#define BLINK_INTERVAL_MS     500U

/* 基础呼吸：间隔 5 ms，步长 4，完整周期约 2 s */
#define BREATH_INTERVAL_MS    5U
#define BREATH_STEP           2U	//呼吸灯周期控制

/* 固定占空比测试：0 为正常运行，1 为固定值测试 */
#define FIXED_DUTY_TEST       0U
#define FIXED_TEST_CCR        200U

/* 按键状态 */
#define KEY_IDLE              0U
#define KEY_CONFIRM_PRESS     1U
#define KEY_WAIT_RELEASE      2U

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */

/* 中断和主循环共享 */
static volatile uint32_t app_ms = 0;
static volatile uint8_t key_irq_flag = 0;

/* 以下变量仅在主循环中使用 */
static uint8_t led_mode = 0;     /* 0 常亮，1 闪烁，2 呼吸 */

static uint8_t key_state = KEY_IDLE;
static uint8_t low_count = 0;
static uint8_t high_count = 0;

static uint16_t led_level = LED_MAX;
static uint8_t breath_up = 1;

static uint32_t sample_tick = 0;
static uint32_t effect_tick = 0;

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

static void App_Init(void);
static void App_Task(void);

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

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
  MX_TIM6_Init();
  MX_TIM10_Init();
  /* USER CODE BEGIN 2 */

/* 设置初始模式和比较值 */
App_Init();

/* 启动 PWM */
if (HAL_TIM_PWM_Start(&htim10, TIM_CHANNEL_1) != HAL_OK)
{
    Error_Handler();
}

/* 清除 TIM6 初始化时可能留下的更新标志 */
__HAL_TIM_SET_COUNTER(&htim6, 0);
__HAL_TIM_CLEAR_FLAG(&htim6, TIM_FLAG_UPDATE);

/* 启动 TIM6 的更新中断 */
if (HAL_TIM_Base_Start_IT(&htim6) != HAL_OK)
{
    Error_Handler();
}

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
	  
	  App_Task();
	  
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

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 16;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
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
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* 写入 TIM10_CH1 的比较值 */
static void LED_SetLevel(uint16_t level)
{
    if (level > LED_MAX)
    {
        level = LED_MAX;
    }

    __HAL_TIM_SET_COMPARE(&htim10, TIM_CHANNEL_1, level);
}


/* 取走并清零按键候选事件 */
static uint8_t Key_TakeEvent(void)
{
    uint8_t event;
    uint32_t old_primask;

    old_primask = __get_PRIMASK();
    __disable_irq();

    event = key_irq_flag;
    key_irq_flag = 0;

    __set_PRIMASK(old_primask);

    return event;
}


/* 切换模式，并重置亮度、方向和计时基准 */
static void LED_EnterMode(uint8_t mode, uint32_t now)
{
    led_mode = mode;
    effect_tick = now;
    breath_up = 1;

    if (led_mode == 2U)
    {
        /* 呼吸模式从熄灭开始 */
        led_level = 0;
    }
    else
    {
        /* 常亮和闪烁模式从全亮开始 */
        led_level = LED_MAX;
    }

    LED_SetLevel(led_level);
}


/* 初始化应用状态 */
static void App_Init(void)
{
    uint32_t now = app_ms;

    key_state = KEY_IDLE;
    low_count = 0;
    high_count = 0;

    sample_tick = now;

    if (FIXED_DUTY_TEST != 0U)
    {
        LED_SetLevel(FIXED_TEST_CCR);
    }
    else
    {
        LED_EnterMode(0U, now);
    }
}


/* 主循环任务：没有长时间阻塞等待 */
static void App_Task(void)
{
    uint32_t now;
    uint32_t gap;
    uint8_t event;
    GPIO_PinState pin;

    /* 固定值测试时，不允许灯效代码覆盖 CCR1 */
    if (FIXED_DUTY_TEST != 0U)
    {
        return;
    }

    now = app_ms;

    /* 同一个毫秒内不重复采样 */
    if (now == sample_tick)
    {
        return;
    }

    gap = (uint32_t)(now - sample_tick);
    sample_tick = now;

    event = Key_TakeEvent();

    /*
     * 如果漏处理了节拍，不能假装过去每毫秒都采样过。
     * 重新累计连续采样次数。
     */
    if (gap > 1U)
    {
        low_count = 0;
        high_count = 0;
    }

    /* 收到候选事件，开始确认按下 */
    if ((key_state == KEY_IDLE) && (event != 0U))
    {
        key_state = KEY_CONFIRM_PRESS;
        low_count = 0;
    }

    pin = HAL_GPIO_ReadPin(GPIOE, GPIO_PIN_0);

    /* ---------- 按键消抖 ---------- */

    switch (key_state)
    {
        case KEY_IDLE:
        {
            /* 等待外部中断的候选事件 */
            break;
        }

        case KEY_CONFIRM_PRESS:
        {
            if (pin == GPIO_PIN_RESET)
            {
                low_count++;

                if (low_count >= KEY_FILTER_COUNT)
                {
                    low_count = 0;
                    high_count = 0;

                    /* 已处理本次按下，必须先稳定释放 */
                    key_state = KEY_WAIT_RELEASE;

                    /* 模式：0 → 1 → 2 → 0 */
                    LED_EnterMode(
                        (uint8_t)((led_mode + 1U) % 3U),
                        now
                    );
                }
            }
            else
            {
                /* 没有连续保持低电平，放弃本次候选 */
                low_count = 0;
                key_state = KEY_IDLE;
            }

            break;
        }

        case KEY_WAIT_RELEASE:
        {
            if (pin == GPIO_PIN_SET)
            {
                high_count++;

                if (high_count >= KEY_FILTER_COUNT)
                {
                    high_count = 0;
                    key_state = KEY_IDLE;
                }
            }
            else
            {
                /* 高电平不连续，重新确认释放 */
                high_count = 0;
            }

            break;
        }

        default:
        {
            key_state = KEY_IDLE;
            low_count = 0;
            high_count = 0;
            break;
        }
    }

    /* ---------- LED 灯效 ---------- */

    if (led_mode == 0U)
    {
        /* 常亮：进入模式时已经设为 800 */
    }
    else if (led_mode == 1U)
    {
        /* 闪烁：每 500 ms 在全灭和全亮之间切换 */
        if ((uint32_t)(now - effect_tick) >= BLINK_INTERVAL_MS)
        {
            effect_tick = now;

            if (led_level == 0U)
            {
                led_level = LED_MAX;
            }
            else
            {
                led_level = 0;
            }

            LED_SetLevel(led_level);
        }
    }
    else if (led_mode == 2U)
    {
        /* 呼吸：每隔指定时间改变一次比较值 */
        if ((uint32_t)(now - effect_tick) >= BREATH_INTERVAL_MS)
        {
            effect_tick = now;

            if (breath_up != 0U)
            {
                /* 变亮，并检查上边界 */
                if (led_level >= (LED_MAX - BREATH_STEP))
                {
                    led_level = LED_MAX;
                    breath_up = 0;
                }
                else
                {
                    led_level += BREATH_STEP;
                }
            }
            else
            {
                /* 变暗，先检查边界，避免无符号数减法下溢 */
                if (led_level <= BREATH_STEP)
                {
                    led_level = 0;
                    breath_up = 1;
                }
                else
                {
                    led_level -= BREATH_STEP;
                }
            }

            LED_SetLevel(led_level);
        }
    }
}


/* 外部中断回调：只记录候选事件 */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
    if (GPIO_Pin == GPIO_PIN_0)
    {
        key_irq_flag = 1;
    }
}


/* TIM6 回调：只维护应用时间 */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
    if (htim->Instance == TIM6)
    {
        app_ms++;
    }
}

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
