#include "Utils/STD_TYPES.h"
#include "Utils/BIT_MATH.h"

#include "HAL/LCD/LCD_interface.h"
#include "HAL/KPD/KPD_interface.h"

#include "Application/Login/Login_interface.h"
#include "Application/DeviceControl/DeviceControl_interface.h"
#include "Application/TemperatureManager/TempManager_interface.h"
#include "Application/CommunicationHandler/CommHandler_interface.h"
#include "Application/AlarmManager/AlarmManager_interface.h"

#define F_CPU 16000000UL
#include <util/delay.h>

typedef enum {
    APP_STATE_IDLE,
    APP_STATE_WAIT_ID,
    APP_STATE_WAIT_PASS,
    APP_STATE_MAIN_MENU, // New Main Menu State
    APP_STATE_STATUS,
    APP_STATE_OPTIONS,
    APP_STATE_DIMMER_CTRL
} AppState_t;

static AppState_t g_AppState = APP_STATE_IDLE;
static u8 g_u8KpdRole = LOGIN_NO_ROLE;

/* Options Menu Config */
const char* g_OptionsStr[] = {"L1", "L2", "L3", "L4", "L5", "Dim"};
#define MAX_OPTIONS 6
static u8 g_u8CurrentOptionIdx = 0;

/* Status Tracking */
static u16 g_u16LastTemp = 0xFFFF;
static u8 g_u8LastACStatus = 0xFF;

void DisplayMainMenu(void);
void DisplayStatus(void);
void DisplayOptions(void);
void DisplayDimmerCtrl(void);
void HandleKpdAction(u8 copy_u8Key);

int main(void)
{
    u8 local_u8Key = KPD_NOT_PRESSED;
    u8 local_u8ID = 0;
    u8 local_u8Pass[4];
    u8 local_u8PassIdx = 0;
    
    LCD_voidInit();
    KPD_voidInit();
    Login_voidInit();
    Device_voidInit();
    Temp_voidInit();
    Comm_voidInit();
    Alarm_voidInit();
    
    Comm_voidSetKpdStatus(0); // Initially no KPD user
    
    LCD_voidDisplayString((u8*)"Smart Home System");
    _delay_ms(500);
    LCD_voidClear();

    g_AppState = APP_STATE_WAIT_ID;
    LCD_voidDisplayString((u8*)"ID: ");


    while(1)
    {
        /* Background Tasks */
        Temp_voidManage();      
        Comm_voidManage();    
        
        /* Real-time Status Update */
        if (g_AppState == APP_STATE_STATUS)
        {
            u16 currentTemp = Temp_u16GetCurrentTemp();
            u8 currentAC = Device_u8GetACStatus();
            
            if (currentTemp != g_u16LastTemp || currentAC != g_u8LastACStatus)
            {
                /* Update LCD without clearing */
                LCD_voidGoToSpecificPosition(LCD_LINE_ONE, 5);
                LCD_voidDisplayNumber(currentTemp);
                LCD_voidDisplayString((u8*)"C "); // space to clear potential extra digit
                
                LCD_voidGoToSpecificPosition(LCD_LINE_ONE, 13);
                if (currentAC == AC_ON) LCD_voidDisplayString((u8*)"ON ");
                else LCD_voidDisplayString((u8*)"OFF");
                
                g_u16LastTemp = currentTemp;
                g_u8LastACStatus = currentAC;
            }
        }  
        
        /* Keypad / LCD Logic */
        KPD_voidGetValue(&local_u8Key);
        
        if (local_u8Key != KPD_NOT_PRESSED)
        {
            switch (g_AppState)
            {
                case APP_STATE_WAIT_ID:
                    local_u8ID = local_u8Key;
                    LCD_voidDisplayChar(local_u8Key);
                    _delay_ms(300);
                    LCD_voidGoToSpecificPosition(LCD_LINE_TWO, 0);
                    LCD_voidDisplayString((u8*)"Pass: ");
                    g_AppState = APP_STATE_WAIT_PASS;
                    local_u8PassIdx = 0;
                    break;

                case APP_STATE_WAIT_PASS:
                    local_u8Pass[local_u8PassIdx++] = local_u8Key;
                    LCD_voidDisplayChar('*');
                    _delay_ms(300);
                    if (local_u8PassIdx == 4)
                    {
                        g_u8KpdRole = Login_u8Authenticate(LOGIN_CH_KPD, local_u8ID, local_u8Pass);
                        LCD_voidClear();
                        if (g_u8KpdRole != LOGIN_NO_ROLE)
                        {
                            Comm_voidSetKpdStatus(1); 
                            LCD_voidDisplayString((u8*)"Login Success!");
                            _delay_ms(500);
                            g_AppState = APP_STATE_MAIN_MENU;
                            DisplayMainMenu();
                        }
                        else
                        {
                            LCD_voidDisplayString((u8*)"Login Failed!");
                            _delay_ms(1000);
                            LCD_voidClear();
                            LCD_voidDisplayString((u8*)"ID: ");
                            g_AppState = APP_STATE_WAIT_ID;
                        }
                    }
                    break;

                case APP_STATE_MAIN_MENU:
                    if (local_u8Key == '1')
                    {
                        g_AppState = APP_STATE_STATUS;
                        DisplayStatus();
                    }
                    else if (local_u8Key == '2')
                    {
                        g_AppState = APP_STATE_OPTIONS;
                        g_u8CurrentOptionIdx = 0;
                        DisplayOptions();
                    }
                    else if (local_u8Key == '3') // Logout
                    {
                        Comm_voidSetKpdStatus(0); 
                        LCD_voidClear();
                        LCD_voidDisplayString((u8*)"Logged Out");
                        _delay_ms(500);
                        LCD_voidClear();
                        LCD_voidDisplayString((u8*)"ID: ");
                        g_AppState = APP_STATE_WAIT_ID;
                    }
                    break;

                case APP_STATE_STATUS:
                     if (local_u8Key == '3') // Back to Main Menu
                    {
                        g_AppState = APP_STATE_MAIN_MENU;
                        DisplayMainMenu();
                    }
                    else if (local_u8Key == '1') // Refresh
                    {
                        DisplayStatus();
                    }
                    break;

                case APP_STATE_OPTIONS:
                    if (local_u8Key == '1') // Back to Main Menu
                    {
                        g_AppState = APP_STATE_MAIN_MENU;
                        DisplayMainMenu();
                    }
                    else
                    {
                        HandleKpdAction(local_u8Key);
                    }
                    break;

                case APP_STATE_DIMMER_CTRL:
                    if (local_u8Key == '1') // Back to Options
                    {
                        g_AppState = APP_STATE_OPTIONS;
                        DisplayOptions();
                    }
                    else
                    {
                         u8 brightness = 0xFF; // Invalid
                         switch(local_u8Key)
                         {
                             case '2': brightness = 0; break;   // 0%
                             case '3': brightness = 64; break;  // 25%
                             case '4': brightness = 128; break; // 50%
                             case '5': brightness = 192; break; // 75%
                             case '6': brightness = 255; break; // 100%
                         }

                         if (brightness != 0xFF)
                         {
                             /* Check Permissions */
                             if (Comm_u8IsKpdUserPermitted() == 0)
                             {
                                 LCD_voidClear();
                                 LCD_voidDisplayString((u8*)"Blocked By Admin");
                                 _delay_ms(1000);
                                 DisplayDimmerCtrl();
                             }
                             else
                             {
                                 Device_voidSetLamp(DIMMER_LAMP, LAMP_ON, brightness);
                                 DisplayDimmerCtrl(); 
                             }
                         }
                    }
                    break;

                default:
                    break;
            }
            
            /* Software Debounce / Prevent Double-Trigger */
            _delay_ms(250);
        }
    }
}

void DisplayMainMenu(void)
{
    LCD_voidClear();
    LCD_voidDisplayString((u8*)"1-Status");
    LCD_voidGoToSpecificPosition(LCD_LINE_TWO, 0);
    LCD_voidDisplayString((u8*)"2-Opt   3-Logout");
}

void DisplayStatus(void)
{
    LCD_voidClear();
    /* Line 1: T:XX C AC:XXX */
    /* Reset Last values to force update next loop or set them here */
    g_u16LastTemp = Temp_u16GetCurrentTemp();
    g_u8LastACStatus = Device_u8GetACStatus();
    
    LCD_voidDisplayString((u8*)"Temp:");
    LCD_voidDisplayNumber(g_u16LastTemp);
    LCD_voidDisplayString((u8*)"C  AC:");
    if (g_u8LastACStatus == AC_ON) LCD_voidDisplayString((u8*)"ON ");
    else LCD_voidDisplayString((u8*)"OFF");
    
    /* Line 2: 3-Back */
    LCD_voidGoToSpecificPosition(LCD_LINE_TWO, 0);
    LCD_voidDisplayString((u8*)"          3-Back");
}

void DisplayOptions(void)
{
    LCD_voidClear();
    /* Line 1: {Device}: 2 On 3 Off OR 2-Set for Dimmer */
    LCD_voidDisplayString((u8*)g_OptionsStr[g_u8CurrentOptionIdx]);
    
    if (g_u8CurrentOptionIdx == 5) // Dimmer
    {
         LCD_voidDisplayString((u8*)": 2-Set");
    }
    else
    {
         LCD_voidDisplayString((u8*)": 2-On  3-Off");
    }
    
    /* Line 2: 1-Back */
    LCD_voidGoToSpecificPosition(LCD_LINE_TWO, 0);
    LCD_voidDisplayString((u8*)"1-Back  ");
    
    /* Arrows at the end of line 2 */
    if (g_u8CurrentOptionIdx > 0)
    {
        LCD_voidGoToSpecificPosition(LCD_LINE_TWO, 14);
        LCD_voidDisplayChar('<');
    }
    if (g_u8CurrentOptionIdx < MAX_OPTIONS - 1)
    {
        LCD_voidGoToSpecificPosition(LCD_LINE_TWO, 15);
        LCD_voidDisplayChar('>');
    }
}

void DisplayDimmerCtrl(void)
{
    LCD_voidClear();
    LCD_voidDisplayString((u8*)"2:0 3:25 4:50");
    LCD_voidGoToSpecificPosition(LCD_LINE_TWO, 0);
    LCD_voidDisplayString((u8*)"5:75 6:100 1-Ret");
}

void HandleKpdAction(u8 copy_u8Key)
{
    if (g_AppState == APP_STATE_OPTIONS)
    {
        /* Navigation */
        if (copy_u8Key == '4') // Left
        {
            if (g_u8CurrentOptionIdx > 0)
            {
                g_u8CurrentOptionIdx--;
                DisplayOptions();
            }
            return;
        }
        else if (copy_u8Key == '6') // Right
        {
            if (g_u8CurrentOptionIdx < MAX_OPTIONS - 1)
            {
                g_u8CurrentOptionIdx++;
                DisplayOptions();
            }
            return;
        }
        
        /* Action Keys */
        if (g_u8CurrentOptionIdx == 5) // Dimmer
        {
            if (copy_u8Key == '2')
            {
                 g_AppState = APP_STATE_DIMMER_CTRL;
                 DisplayDimmerCtrl();
            }
            return;
        }

        /* Standard Lamps (L1-L5) */
        u8 state = (copy_u8Key == '2') ? LAMP_ON : (copy_u8Key == '3' ? LAMP_OFF : 0xFF);
        if (state == 0xFF) return;

        /* Check if Admin permitted this action */
        if (Comm_u8IsKpdUserPermitted() == 0)
        {
            LCD_voidClear();
            LCD_voidDisplayString((u8*)"Blocked By Admin");
            _delay_ms(1000);
            DisplayOptions();
            return;
        }

        if (g_u8CurrentOptionIdx < 5) // Lamps 1-5
        {
            Device_voidSetLamp(g_u8CurrentOptionIdx + 1, state, 0);
        }
    }
}

