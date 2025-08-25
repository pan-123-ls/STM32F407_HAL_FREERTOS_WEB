// IP地址验证函数
function validateIP(input) {
    const errorSpan = document.getElementById('ipError');
    const ipPattern = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/;
    
    if (!ipPattern.test(input.value)) {
        errorSpan.textContent = "格式错误: 应为 xxx.xxx.xxx.xxx";
        input.classList.add('invalid');
        return false;
    }
    
    const parts = input.value.split('.');
    for (let part of parts) {
        const num = parseInt(part, 10);
        if (isNaN(num) || num < 0 || num > 255) {
            errorSpan.textContent = "数值超出范围 (0-255)";
            input.classList.add('invalid');
            return false;
        }
    }
    
    errorSpan.textContent = "";
    input.classList.remove('invalid');
    return true;
}

// 配置表单验证
function validateConfig() {
    const ipInput = document.getElementById('ip');
    if (!validateIP(ipInput)) {
        alert("请修正IP地址错误");
        return false;
    }
    return true;
}

// 发送控制命令
function sendCommand(command) {
    fetch(`/api/control?cmd=${command}`, { method: "POST" })
        .then(response => {
            if (response.ok) {
                alert("命令已发送");
            } else {
                alert("命令发送失败");
            }
        });
}

// 实时更新传感器数据
function updateSensorData() {
    console.log('Fetching sensor data...');
    
    // 不要添加时间戳参数，或者使用其他方式防止缓存
    const url = '/api/sensors';
    
    fetch(url, {
        method: 'GET',
        headers: {
            'Accept': 'application/json',
            'Cache-Control': 'no-cache, no-store, must-revalidate',
            'Pragma': 'no-cache',
            'Expires': '0'
        },
        signal: AbortSignal.timeout(5000) // 5秒超时
    })
    .then(response => {
        console.log('Response status:', response.status, response.statusText);
        
        if (!response.ok) {
            throw new Error(`HTTP error! status: ${response.status}`);
        }
        
        return response.text().then(text => {
            console.log('Raw response:', text);
            try {
                return JSON.parse(text);
            } catch (e) {
                console.error('JSON parse error:', e, 'for text:', text);
                throw new Error('Invalid JSON response');
            }
        });
    })
    .then(data => {
        console.log('Parsed data:', data);
        document.getElementById('temperature').textContent = data.temperature.toFixed(1);
        document.getElementById('humidity').textContent = data.humidity.toFixed(1);
    })
    .catch(error => {
        console.error('Error fetching sensor data:', error);
        document.getElementById('temperature').textContent = 'Error';
        document.getElementById('humidity').textContent = 'Error';
        
        // 5秒后重试
        setTimeout(updateSensorData, 5000);
    });
}

// 页面加载完成后启动定时更新
document.addEventListener('DOMContentLoaded', () => {
    console.log('DOM loaded, starting sensor updates');
    updateSensorData();
    setInterval(updateSensorData, 2000); // 每2秒更新一次
});
