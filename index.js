const express = require('express');
const cors = require('cors');
require('dotenv').config();
const { createClient } = require('@supabase/supabase-js');

const app = express();
app.use(cors());
app.use(express.json());

// Supabase se connect karein (.env file se)
const supabase = createClient(process.env.SUPABASE_URL, process.env.SUPABASE_KEY);

// 1. Hardware/Wokwi se data RECEIVE karne ka API (POST Request)
app.post('/api/data', async (req, res) => {
  const { soil, temp, hum, lux } = req.body;
  
  const { data, error } = await supabase
    .from('readings')
    .insert([{ soil, temp, hum, lux }]);

  if (error) {
    console.error(error);
    return res.status(400).json({ error: error.message });
  }
  console.log("Data saved:", data);
  res.json({ message: 'Data saved successfully!', data });
});

// 2. Dashboard ke liye data SEND karne ka API (GET Request)
app.get('/api/data', async (req, res) => {
  const { data, error } = await supabase
    .from('readings')
    .select('*')
    .order('created_at', { ascending: false })
    .limit(20);

  if (error) return res.status(400).json({ error: error.message });
  res.json(data.reverse());
});

// Server ko start karein
app.listen(3001, () => {
  console.log('Backend server running on http://localhost:3001');
});